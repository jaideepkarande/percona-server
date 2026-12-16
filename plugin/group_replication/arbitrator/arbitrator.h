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

#ifndef GR_ARBITRATOR_INCLUDED
#define GR_ARBITRATOR_INCLUDED

#include <chrono>
#include <condition_variable>
#include <deque>
#include <future>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "plugin/group_replication/arbitrator/arbitrator_member_info.h"
#include "plugin/group_replication/arbitrator/arbitrator_options.h"
#include "plugin/group_replication/arbitrator/arbitrator_view.h"
#include "plugin/group_replication/libmysqlgcs/include/mysql/gcs/gcs_communication_event_listener.h"
#include "plugin/group_replication/libmysqlgcs/include/mysql/gcs/gcs_control_event_listener.h"
#include "plugin/group_replication/libmysqlgcs/include/mysql/gcs/gcs_interface.h"

namespace gr_arbitrator {

/**
  The arbitrator: a voting member of a Group Replication group that holds no
  data.

  GCS calls the listener methods on its own delivery thread. They only
  record facts and queue events; every action that changes the membership
  (leave, finalize, rejoin) runs on the thread that called run().
*/
class Arbitrator final : public Gcs_control_event_listener,
                         public Gcs_communication_event_listener {
 public:
  explicit Arbitrator(const Arbitrator_options &options);
  ~Arbitrator() override;

  Arbitrator(const Arbitrator &) = delete;
  Arbitrator &operator=(const Arbitrator &) = delete;

  /** Join, arbitrate until told to stop or a rule says leave. */
  Exit_code run();

  /** Ask run() to leave the group and return EXIT_OK (signal handler). */
  void request_stop();

  /** Ask run() to reopen the log file. */
  void request_log_reopen();

  // Gcs_control_event_listener
  void on_view_changed(const Gcs_view &new_view,
                       const Exchanged_data &exchanged_data) const override;
  Gcs_message_data *get_exchangeable_data() const override;
  void on_suspicions(
      const std::vector<Gcs_member_identifier> &members,
      const std::vector<Gcs_member_identifier> &unreachable) const override;

  // Gcs_communication_event_listener
  void on_message_received(const Gcs_message &message) const override;

 private:
  enum class Event_type {
    VIEW,
    LEFT,
    EXPELLED,
    CUT_OFF,
    CONTACT_RESTORED,
    STOP,
    REOPEN_LOG,
    FATAL
  };

  struct Event {
    Event_type type;
    View_decision decision;
    Exit_code exit_code{EXIT_OK};
    std::string reason;
  };

  using Clock = std::chrono::steady_clock;

  void post(Event event) const;

  /** Start GCS and join. @return true on error */
  bool start_gcs();
  /** Leave the group (if joined) and stop GCS. */
  void stop_gcs();

  /** True once request_stop() was called. */
  bool stop_requested() const;

  /**
    One membership session: join and arbitrate until it ends.

    @param[out] expelled  the session ended because the group expelled us
    @param[out] joined    a view was received in this session
  */
  Exit_code arbitrate(bool *expelled, bool *joined);

  void handle_group_action(const Gcs_message &message) const;
  bool is_data_member(const std::string &gcs_id) const;

  const Arbitrator_options m_options;
  std::string m_uuid;
  Local_member m_local;

  Gcs_interface *m_gcs{nullptr};
  Gcs_control_interface *m_control{nullptr};
  Gcs_communication_interface *m_communication{nullptr};

  /* State shared with the GCS thread. */
  mutable std::mutex m_lock;
  mutable std::condition_variable m_cond;
  mutable std::deque<Event> m_events;
  mutable std::map<std::string, Member_record> m_known_members;
  mutable std::vector<std::string> m_view_members;
  mutable bool m_in_group{false};
  /// Set by request_stop(); never cleared, so a stop is never lost.
  bool m_stop_requested{false};
  mutable bool m_protocol_change_pending{false};
  mutable unsigned int m_pending_protocol{0};
  mutable std::vector<std::future<void>> m_protocol_changes;
};

/** A random RFC 4122 version 4 UUID. */
std::string generate_uuid();

}  // namespace gr_arbitrator

#endif  // GR_ARBITRATOR_INCLUDED
