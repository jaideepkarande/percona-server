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

#ifndef GR_ARBITRATOR_VIEW_INCLUDED
#define GR_ARBITRATOR_VIEW_INCLUDED

#include <map>
#include <set>
#include <string>
#include <vector>

#include "plugin/group_replication/arbitrator/arbitrator_member_info.h"
#include "plugin/group_replication/arbitrator/arbitrator_options.h"

namespace gr_arbitrator {

/** A membership view as the arbitrator sees it. */
struct View_input {
  /** GCS ids of the members of the view. */
  std::vector<std::string> members;
  /** GCS ids of the members that joined in this view. */
  std::vector<std::string> joined;
  /** GCS id of the arbitrator itself. */
  std::string self;
  /** Member info known for the members, by GCS id. */
  std::map<std::string, Member_record> known;
  /**
    This is the arbitrator's first view since it joined. GCS then reports
    every member as joined, so `joined` cannot tell newcomers apart.
  */
  bool first_view{false};
};

/** What the arbitrator must do after a view. */
struct View_decision {
  /** Leave the group and exit with exit_code. */
  bool leave{false};
  Exit_code exit_code{EXIT_OK};
  std::string reason;
  /**
    UUIDs of members that do not support arbitrators. Non-empty with
    leave == false means: start (or keep) the grace timer.
  */
  std::set<std::string> unsupported_members;
  size_t data_members{0};
  size_t arbitrators{0};
};

/**
  Apply the arbitrator rules to a view:

  - more than one arbitrator: the newcomer yields; among arbitrators that
    joined together, the lowest UUID stays (EXIT_DUPLICATE_ARBITRATOR);
  - no data member left (EXIT_NO_DATA_MEMBER);
  - a member without arbitrator support: leave at once when the arbitrator
    is joining (EXIT_UNSUPPORTED_GROUP), otherwise report it for the grace
    timer.

  A member whose info is unknown is counted as a data member, so missing
  information never makes the arbitrator leave.
*/
View_decision evaluate_view(const View_input &view);

/**
  @return true when the arbitrator is in a minority partition and every
          data member is unreachable, i.e. no data member can be reached
          and no new view will be installed.

  @param members      GCS ids of the current view
  @param unreachable  GCS ids suspected unreachable
  @param known        member info by GCS id
*/
bool is_cut_off_from_data_members(
    const std::vector<std::string> &members,
    const std::vector<std::string> &unreachable,
    const std::map<std::string, Member_record> &known);

}  // namespace gr_arbitrator

#endif  // GR_ARBITRATOR_VIEW_INCLUDED
