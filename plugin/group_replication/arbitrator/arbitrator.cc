/* Copyright (c) 2026 Percona LLC and/or its affiliates. All rights reserved.

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; version 2 of the License.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program; if not, write to the Free Software
   Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA */

#include "plugin/group_replication/arbitrator/arbitrator.h"

#include <algorithm>
#include <cstdio>
#include <random>
#include <sstream>

#include "plugin/group_replication/arbitrator/arbitrator_log.h"
#include "plugin/group_replication/include/plugin_messages/group_action_message.h"
#include "plugin/group_replication/libmysqlgcs/include/mysql/gcs/gcs_logging.h"

namespace gr_arbitrator {

namespace {

constexpr const char *GCS_ENGINE = "xcom";
/** How long to wait for our own leave view before finalizing GCS. */
constexpr std::chrono::seconds LEAVE_TIMEOUT{30};

std::string host_of(const std::string &address) {
  return address.substr(0, address.rfind(':'));
}

uint16_t port_of(const std::string &address) {
  return static_cast<uint16_t>(
      std::stoul(address.substr(address.rfind(':') + 1)));
}

std::string ids_to_string(const std::vector<std::string> &ids) {
  std::string result;
  for (const std::string &id : ids) {
    if (!result.empty()) result += ", ";
    result += id;
  }
  return result;
}

}  // namespace

std::string generate_uuid() {
  std::random_device device;
  std::mt19937_64 generator(
      (static_cast<uint64_t>(device()) << 32) ^ device() ^
      static_cast<uint64_t>(std::chrono::high_resolution_clock::now()
                                .time_since_epoch()
                                .count()));
  std::uniform_int_distribution<int> nibble(0, 15);
  const char *hex = "0123456789abcdef";
  std::string uuid(36, '-');
  for (size_t i = 0; i < uuid.size(); i++) {
    if (i == 8 || i == 13 || i == 18 || i == 23) continue;
    uuid[i] = hex[nibble(generator)];
  }
  uuid[14] = '4';                             // version 4
  uuid[19] = hex[8 + nibble(generator) % 4];  // variant 10xx
  /*
    Sort after every ordinary UUID. A data member without arbitrator support
    ranks equal-weight candidates by UUID; this way such a member never
    picks the arbitrator when data members also have weight 0.
  */
  for (size_t i = 0; i < 8; i++) uuid[i] = 'f';
  return uuid;
}

Arbitrator::Arbitrator(const Arbitrator_options &options) : m_options(options) {
  m_uuid = options.server_uuid.empty() ? generate_uuid() : options.server_uuid;
  m_local.hostname = host_of(options.local_address);
  m_local.port = port_of(options.local_address);
  m_local.version = build_version_hex();
}

Arbitrator::~Arbitrator() { stop_gcs(); }

void Arbitrator::post(Event event) const {
  {
    std::lock_guard<std::mutex> guard(m_lock);
    m_events.push_back(std::move(event));
  }
  m_cond.notify_all();
}

void Arbitrator::request_stop() {
  {
    std::lock_guard<std::mutex> guard(m_lock);
    m_stop_requested = true;
  }
  m_cond.notify_all();
}

bool Arbitrator::stop_requested() const {
  std::lock_guard<std::mutex> guard(m_lock);
  return m_stop_requested;
}

void Arbitrator::request_log_reopen() {
  Event event;
  event.type = Event_type::REOPEN_LOG;
  post(event);
}

bool Arbitrator::start_gcs() {
  m_gcs = Gcs_interface_factory::get_interface_implementation(GCS_ENGINE);
  if (m_gcs == nullptr) {
    log_error("Could not create the group communication engine.");
    return true;
  }
  if (m_gcs->set_logger(&Log::instance()) != GCS_OK) {
    log_error("Could not set the group communication logger.");
    return true;
  }
  /*
    No MySQL network provider (an arbitrator only speaks the XCom stack) and
    no network namespace manager. The struct is an aggregate: value-initialise
    it, or the namespace manager pointer is garbage that XCom calls into.
  */
  Gcs_interface_runtime_requirements requirements{};
  requirements.provider = nullptr;
  requirements.namespace_manager = nullptr;
  m_gcs->setup_runtime_resources(requirements);

  if (m_options.debug) Gcs_debug_options::force_debug_options("GCS_DEBUG_ALL");

  Gcs_interface_parameters parameters;
  build_gcs_parameters(m_options, parameters);
  if (m_gcs->initialize(parameters) != GCS_OK) {
    log_error(
        "Could not initialize the group communication engine. Check the "
        "options; the arbitrator supports only the XCom communication "
        "stack.");
    return true;
  }

  const Gcs_group_identifier group_id(m_options.group_name);
  m_control = m_gcs->get_control_session(group_id);
  m_communication = m_gcs->get_communication_session(group_id);
  if (m_control == nullptr || m_communication == nullptr) {
    log_error("Could not open the group communication session.");
    return true;
  }
  {
    std::lock_guard<std::mutex> guard(m_lock);
    m_local.uuid = m_uuid;
    m_local.gcs_member_id =
        m_control->get_local_member_identifier().get_member_id();
  }
  m_control->add_event_listener(*this);
  m_communication->add_event_listener(*this);

  log_info("Joining group " + m_options.group_name + " as arbitrator " +
           m_uuid + " (" + m_options.local_address + "), seeds " +
           m_options.group_seeds + ".");
  if (m_control->join() != GCS_OK) {
    log_error("The request to join the group failed.");
    return true;
  }
  return false;
}

void Arbitrator::stop_gcs() {
  if (m_gcs == nullptr) return;

  bool in_group = false;
  {
    std::lock_guard<std::mutex> guard(m_lock);
    in_group = m_in_group;
  }
  if (m_control != nullptr && in_group && m_control->leave() == GCS_OK) {
    std::unique_lock<std::mutex> guard(m_lock);
    const auto deadline = Clock::now() + LEAVE_TIMEOUT;
    while (m_in_group) {
      if (m_cond.wait_until(guard, deadline) == std::cv_status::timeout) {
        log_warning("Timed out waiting to leave the group.");
        break;
      }
    }
  }

  /*
    Do not remove the listeners: GCS iterates its listener map, unlocked, on
    the delivery thread, which may still be inside our on_view_changed().
    finalize() stops that thread before the interfaces (and their listener
    maps) go away, and this object outlives them.
  */
  m_gcs->finalize();
  Gcs_interface_factory::cleanup(GCS_ENGINE);
  m_gcs = nullptr;
  m_control = nullptr;
  m_communication = nullptr;

  std::lock_guard<std::mutex> guard(m_lock);
  m_in_group = false;
  m_events.clear();
  m_known_members.clear();
  m_view_members.clear();
  m_protocol_change_pending = false;
  m_protocol_changes.clear();
}

Exit_code Arbitrator::run() {
  // Rejoin attempts made since the last expel.
  uint64_t rejoins = 0;
  bool rejoining = false;
  while (true) {
    if (stop_requested()) return EXIT_OK;

    bool expelled = false;
    bool joined = false;
    const Exit_code code = arbitrate(&expelled, &joined);
    // A rejoin attempt that got into the group ends this series of attempts.
    if (joined) rejoins = 0;
    if (!expelled) {
      // While rejoining, a failed join is a failed attempt, not the end.
      if (!(rejoining && code == EXIT_JOIN_FAILED)) return code;
    }
    if (stop_requested()) return EXIT_OK;
    rejoining = true;

    if (rejoins >= m_options.rejoin_tries) {
      log_error("Expelled from the group and " + std::to_string(rejoins) +
                " rejoin attempt(s) failed; exiting.");
      return EXIT_REJOIN_FAILED;
    }
    // The first attempt is made at once; later ones wait --rejoin-interval.
    const uint64_t wait_seconds = rejoins == 0 ? 0 : m_options.rejoin_interval;
    rejoins++;
    log_info("Rejoin attempt " + std::to_string(rejoins) + " of " +
             std::to_string(m_options.rejoin_tries) + " in " +
             std::to_string(wait_seconds) + " second(s).");

    // Wait, but leave at once on SIGTERM/SIGINT.
    std::unique_lock<std::mutex> guard(m_lock);
    const auto deadline = Clock::now() + std::chrono::seconds(wait_seconds);
    while (Clock::now() < deadline) {
      if (m_stop_requested) return EXIT_OK;
      m_cond.wait_until(guard, deadline);
    }
    if (m_stop_requested) return EXIT_OK;
    if (m_options.server_uuid.empty()) m_uuid = generate_uuid();
  }
}

Exit_code Arbitrator::arbitrate(bool *expelled, bool *joined_out) {
  *expelled = false;
  *joined_out = false;
  if (start_gcs()) {
    stop_gcs();
    return EXIT_JOIN_FAILED;
  }

  bool joined = false;
  const auto join_deadline =
      Clock::now() + std::chrono::seconds(m_options.join_timeout);
  bool cut_off = false;
  Clock::time_point cut_off_deadline{};
  bool grace_running = false;
  Clock::time_point grace_deadline{};
  std::set<std::string> unsupported_members;

  auto leave_with = [this](Exit_code code, const std::string &reason) {
    if (code == EXIT_OK)
      log_info(reason);
    else
      log_error(reason);
    stop_gcs();
    return code;
  };

  while (true) {
    Clock::time_point deadline = Clock::time_point::max();
    if (!joined) deadline = join_deadline;
    if (cut_off && m_options.unreachable_majority_timeout > 0)
      deadline = std::min(deadline, cut_off_deadline);
    if (grace_running) deadline = std::min(deadline, grace_deadline);

    Event event;
    bool have_event = false;
    {
      std::unique_lock<std::mutex> guard(m_lock);
      while (m_events.empty() && !m_stop_requested) {
        if (deadline == Clock::time_point::max())
          m_cond.wait(guard);
        else if (m_cond.wait_until(guard, deadline) == std::cv_status::timeout)
          break;
      }
      if (m_stop_requested) {
        event.type = Event_type::STOP;
        have_event = true;
      } else if (!m_events.empty()) {
        event = m_events.front();
        m_events.pop_front();
        have_event = true;
      }
    }

    const auto now = Clock::now();
    if (!have_event) {
      if (!joined && now >= join_deadline)
        return leave_with(EXIT_JOIN_FAILED,
                          "No group view received within " +
                              std::to_string(m_options.join_timeout) +
                              " second(s) of the join request. Check "
                              "--group-seeds, --group-name, the data members' "
                              "group_replication_ip_allowlist and that they "
                              "use the XCOM communication stack.");
      if (cut_off && m_options.unreachable_majority_timeout > 0 &&
          now >= cut_off_deadline)
        return leave_with(
            EXIT_NO_DATA_MEMBER,
            "No data member was reachable for " +
                std::to_string(m_options.unreachable_majority_timeout) +
                " second(s) while in a minority; leaving the "
                "group.");
      if (grace_running && now >= grace_deadline) {
        if (!unsupported_members.empty())
          return leave_with(
              EXIT_UNSUPPORTED_GROUP,
              "Member(s) without arbitrator support stayed in the group "
              "for " +
                  std::to_string(m_options.unsupported_member_grace) +
                  " second(s); leaving the group. Upgrade every member to a "
                  "version that supports arbitrators.");
        grace_running = false;
      }
      continue;
    }

    switch (event.type) {
      case Event_type::VIEW: {
        const View_decision &decision = event.decision;
        if (!joined) {
          joined = true;
          *joined_out = true;
          log_info("Joined the group as arbitrator.");
        }
        std::vector<std::string> members;
        {
          std::lock_guard<std::mutex> guard(m_lock);
          members = m_view_members;
        }
        log_info("Group view: " + ids_to_string(members) +
                 "; data members: " + std::to_string(decision.data_members) +
                 ", arbitrators: " + std::to_string(decision.arbitrators) +
                 ", majority: " + std::to_string(members.size() / 2 + 1) + ".");
        if (decision.leave)
          return leave_with(decision.exit_code, decision.reason);

        unsupported_members = decision.unsupported_members;
        if (!unsupported_members.empty() && !grace_running) {
          grace_running = true;
          grace_deadline =
              now + std::chrono::seconds(m_options.unsupported_member_grace);
          log_warning(
              "A member without arbitrator support joined the group; the "
              "arbitrator leaves in " +
              std::to_string(m_options.unsupported_member_grace) +
              " second(s) unless it leaves first.");
        } else if (unsupported_members.empty() && grace_running) {
          grace_running = false;
          log_info("No member without arbitrator support is left.");
        }
        break;
      }
      case Event_type::EXPELLED:
      case Event_type::LEFT:
        log_warning("The arbitrator was expelled from the group.");
        stop_gcs();
        *expelled = true;
        return EXIT_OK;
      case Event_type::CUT_OFF:
        if (!cut_off) {
          cut_off = true;
          cut_off_deadline = now + std::chrono::seconds(
                                       m_options.unreachable_majority_timeout);
          log_warning(
              "In a minority with every data member unreachable." +
              std::string(
                  m_options.unreachable_majority_timeout > 0
                      ? " Leaving in " +
                            std::to_string(
                                m_options.unreachable_majority_timeout) +
                            " second(s) unless contact is restored."
                      : ""));
        }
        break;
      case Event_type::CONTACT_RESTORED:
        if (cut_off) {
          cut_off = false;
          log_info("Contact with the data members restored.");
        }
        break;
      case Event_type::STOP:
        return leave_with(EXIT_OK, "Stop requested; leaving the group.");
      case Event_type::REOPEN_LOG:
        Log::instance().reopen();
        log_info("Log file reopened.");
        break;
      case Event_type::FATAL:
        return leave_with(event.exit_code, event.reason);
    }
  }
}

void Arbitrator::on_view_changed(const Gcs_view &new_view,
                                 const Exchanged_data &exchanged_data) const {
  Event event;
  {
    std::lock_guard<std::mutex> guard(m_lock);
    const std::string self = m_local.gcs_member_id;

    if (new_view.get_error_code() == Gcs_view::MEMBER_EXPELLED) {
      m_in_group = false;
      event.type = Event_type::EXPELLED;
    } else {
      bool self_leaving = false;
      for (const Gcs_member_identifier &member : new_view.get_leaving_members())
        if (member.get_member_id() == self) self_leaving = true;

      if (self_leaving) {
        m_in_group = false;
        event.type = Event_type::LEFT;
      } else {
        m_in_group = true;

        // Accept only what each member says about itself.
        for (const auto &entry : exchanged_data) {
          if (entry.first == nullptr || entry.second == nullptr) continue;
          std::vector<Member_record> records;
          if (decode_exchange_data(entry.second->get_payload(),
                                   entry.second->get_payload_length(),
                                   &records)) {
            log_warning("Malformed member information from " +
                        entry.first->get_member_id() + "; ignored.");
            continue;
          }
          for (const Member_record &record : records)
            if (record.gcs_member_id == entry.first->get_member_id())
              m_known_members[record.gcs_member_id] = record;
        }

        View_input input;
        input.self = self;
        // m_view_members is cleared whenever GCS stops (also on rejoin).
        input.first_view = m_view_members.empty();
        for (const Gcs_member_identifier &member : new_view.get_members())
          input.members.push_back(member.get_member_id());
        for (const Gcs_member_identifier &member :
             new_view.get_joined_members())
          input.joined.push_back(member.get_member_id());

        // Forget members that are gone.
        for (auto it = m_known_members.begin(); it != m_known_members.end();) {
          if (std::find(input.members.begin(), input.members.end(),
                        it->first) == input.members.end())
            it = m_known_members.erase(it);
          else
            ++it;
        }
        input.known = m_known_members;
        m_view_members = input.members;

        event.type = Event_type::VIEW;
        event.decision = evaluate_view(input);
      }
    }
  }
  post(event);
}

Gcs_message_data *Arbitrator::get_exchangeable_data() const {
  std::vector<unsigned char> encoded;
  {
    std::lock_guard<std::mutex> guard(m_lock);
    encoded = encode_exchange_data(m_local);
  }
  auto *data = new Gcs_message_data(0, encoded.size());
  if (data->append_to_payload(encoded.data(), encoded.size())) {
    delete data;
    return nullptr;
  }
  return data;
}

void Arbitrator::on_suspicions(
    const std::vector<Gcs_member_identifier> &members,
    const std::vector<Gcs_member_identifier> &unreachable) const {
  std::vector<std::string> member_ids;
  std::vector<std::string> unreachable_ids;
  for (const Gcs_member_identifier &member : members)
    member_ids.push_back(member.get_member_id());
  for (const Gcs_member_identifier &member : unreachable)
    unreachable_ids.push_back(member.get_member_id());

  bool cut_off = false;
  {
    std::lock_guard<std::mutex> guard(m_lock);
    cut_off = is_cut_off_from_data_members(member_ids, unreachable_ids,
                                           m_known_members);
  }
  Event event;
  event.type = cut_off ? Event_type::CUT_OFF : Event_type::CONTACT_RESTORED;
  post(event);
}

bool Arbitrator::is_data_member(const std::string &gcs_id) const {
  auto it = m_known_members.find(gcs_id);
  return it != m_known_members.end() && !it->second.arbitrator;
}

void Arbitrator::on_message_received(const Gcs_message &message) const {
  /*
    Everything the group sends is dropped, except the communication protocol
    group action: the arbitrator must speak the protocol the data members
    moved to, or every later join is refused.
  */
  const Gcs_message_data &data = message.get_message_data();
  Plugin_gcs_message::enum_cargo_type cargo_type =
      Plugin_gcs_message::CT_UNKNOWN;
  if (Plugin_gcs_message::get_cargo_type(
          data.get_payload(), data.get_payload_length(), &cargo_type))
    return;
  if (cargo_type == Plugin_gcs_message::CT_GROUP_ACTION_MESSAGE)
    handle_group_action(message);
}

void Arbitrator::handle_group_action(const Gcs_message &message) const {
  const Gcs_message_data &data = message.get_message_data();
  Group_action_message action(data.get_payload(), data.get_payload_length());
  if (action.has_error() ||
      action.get_group_action_message_type() !=
          Group_action_message::ACTION_SET_COMMUNICATION_PROTOCOL_MESSAGE)
    return;

  std::lock_guard<std::mutex> guard(m_lock);
  const Gcs_protocol_version version = action.get_gcs_protocol();

  switch (action.get_group_action_message_phase()) {
    case Group_action_message::ACTION_START_PHASE:
      /*
        Members may still refuse the action (another action running, a
        member recovering, ...). Only remember it.
      */
      m_protocol_change_pending = true;
      m_pending_protocol = static_cast<unsigned int>(version);
      return;
    case Group_action_message::ACTION_ABORT_PHASE:
      m_protocol_change_pending = false;
      return;
    case Group_action_message::ACTION_END_PHASE:
      break;
    default:
      return;
  }

  // A data member executed the action: every member switched.
  if (!is_data_member(message.get_origin().get_member_id())) return;
  m_protocol_change_pending = false;
  if (m_communication == nullptr) return;

  if (version > Gcs_protocol_version::HIGHEST_KNOWN) {
    Event event;
    event.type = Event_type::FATAL;
    event.exit_code = EXIT_UNSUPPORTED_GROUP;
    event.reason = "The group moved to communication protocol version " +
                   std::to_string(static_cast<unsigned int>(version)) +
                   ", which this arbitrator does not support.";
    m_events.push_back(std::move(event));
    m_cond.notify_all();
    return;
  }
  if (m_communication->get_protocol_version() == version) return;

  auto result = m_communication->set_protocol_version(version);
  if (result.first) {
    /*
      Do not wait on the future here: this is the GCS delivery thread. The
      change completes on its own since the arbitrator sends nothing.
    */
    m_protocol_changes.push_back(std::move(result.second));
    log_info("Switched to communication protocol version " +
             std::to_string(static_cast<unsigned int>(version)) +
             " with the group.");
  } else {
    /*
      Staying on the old protocol would make GCS refuse every later joiner
      (the members would announce different versions): leave instead.
    */
    Event event;
    event.type = Event_type::FATAL;
    event.exit_code = EXIT_UNSUPPORTED_GROUP;
    event.reason = "Could not switch to communication protocol version " +
                   std::to_string(static_cast<unsigned int>(version)) +
                   " with the group; leaving it.";
    m_events.push_back(std::move(event));
    m_cond.notify_all();
  }
}

}  // namespace gr_arbitrator
