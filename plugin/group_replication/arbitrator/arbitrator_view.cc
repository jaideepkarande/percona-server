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

#include "plugin/group_replication/arbitrator/arbitrator_view.h"

#include <algorithm>

namespace gr_arbitrator {

namespace {

bool contains(const std::vector<std::string> &list, const std::string &item) {
  return std::find(list.begin(), list.end(), item) != list.end();
}

const Member_record *find_record(const View_input &view,
                                 const std::string &gcs_id) {
  auto it = view.known.find(gcs_id);
  return it == view.known.end() ? nullptr : &it->second;
}

}  // namespace

View_decision evaluate_view(const View_input &view) {
  View_decision decision;

  const Member_record *self = find_record(view, view.self);
  // On its first view the arbitrator is a newcomer, whatever `joined` says.
  const bool self_joined = view.first_view || contains(view.joined, view.self);
  const std::string self_uuid = self != nullptr ? self->uuid : std::string();

  std::vector<const Member_record *> arbitrators;
  for (const std::string &gcs_id : view.members) {
    const Member_record *record = find_record(view, gcs_id);
    if (record == nullptr) {
      // Unknown: never a reason to leave.
      decision.data_members++;
      continue;
    }
    if (record->arbitrator) {
      arbitrators.push_back(record);
      continue;
    }
    decision.data_members++;
    if (!record->arbitrator_capable)
      decision.unsupported_members.insert(record->uuid);
  }
  decision.arbitrators = arbitrators.size();

  /*
    Members are keyed by server UUID: another member with our UUID would
    make the data members confuse the two (e.g. take a data member for the
    arbitrator).
  */
  if (!self_uuid.empty()) {
    for (const std::string &gcs_id : view.members) {
      if (gcs_id == view.self) continue;
      const Member_record *record = find_record(view, gcs_id);
      if (record != nullptr && record->uuid == self_uuid) {
        decision.leave = true;
        decision.exit_code = EXIT_BAD_OPTIONS;
        decision.reason = "The member " + gcs_id + " already uses the UUID " +
                          self_uuid +
                          "; give the arbitrator a unique --server-uuid.";
        return decision;
      }
    }
  }

  // At most one arbitrator per group.
  if (arbitrators.size() > 1) {
    bool established_arbitrator_exists = false;
    std::string lowest_uuid;
    for (const Member_record *arbitrator : arbitrators) {
      if (!contains(view.joined, arbitrator->gcs_member_id))
        established_arbitrator_exists = true;
    }
    /*
      On our first view every member looks joined: any other arbitrator may
      be the established one, so we yield. (Two arbitrators started at the
      same moment then both leave; the operator restarts one.)
    */
    if (view.first_view) established_arbitrator_exists = true;
    for (const Member_record *arbitrator : arbitrators) {
      const bool joined = contains(view.joined, arbitrator->gcs_member_id);
      /*
        When an established arbitrator exists, only newcomers compete (and
        all of them lose). Otherwise all arbitrators joined together, or
        they come from builds without this rule: the lowest UUID stays.
      */
      if (established_arbitrator_exists && joined) continue;
      if (lowest_uuid.empty() || arbitrator->uuid < lowest_uuid)
        lowest_uuid = arbitrator->uuid;
    }
    const bool i_lose = (established_arbitrator_exists && self_joined) ||
                        self_uuid != lowest_uuid;
    if (i_lose) {
      decision.leave = true;
      decision.exit_code = EXIT_DUPLICATE_ARBITRATOR;
      decision.reason =
          "The group already has an arbitrator; a group needs only one.";
      return decision;
    }
  }

  if (decision.data_members == 0) {
    decision.leave = true;
    decision.exit_code = EXIT_NO_DATA_MEMBER;
    decision.reason = "No data member is left in the group.";
    return decision;
  }

  if (!decision.unsupported_members.empty() && self_joined) {
    decision.leave = true;
    decision.exit_code = EXIT_UNSUPPORTED_GROUP;
    decision.reason =
        "The group has a member that does not support arbitrators.";
    return decision;
  }

  return decision;
}

bool is_cut_off_from_data_members(
    const std::vector<std::string> &members,
    const std::vector<std::string> &unreachable,
    const std::map<std::string, Member_record> &known) {
  if (members.empty()) return false;
  const size_t reachable =
      members.size() - std::min(members.size(), unreachable.size());
  const bool in_minority = reachable * 2 <= members.size();
  if (!in_minority) return false;

  size_t data_members = 0;
  for (const std::string &gcs_id : members) {
    auto it = known.find(gcs_id);
    const bool is_arbitrator = it != known.end() && it->second.arbitrator;
    if (is_arbitrator) continue;
    data_members++;
    if (!contains(unreachable, gcs_id)) return false;
  }
  return data_members > 0;
}

}  // namespace gr_arbitrator
