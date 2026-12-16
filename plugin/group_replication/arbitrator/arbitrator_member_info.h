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

#ifndef GR_ARBITRATOR_MEMBER_INFO_INCLUDED
#define GR_ARBITRATOR_MEMBER_INFO_INCLUDED

#include <cstdint>
#include <string>
#include <vector>

#include "plugin/group_replication/include/gcs_plugin_messages.h"

namespace gr_arbitrator {

/*
  Wire ids of the Group_member_info payload items the arbitrator writes or
  reads. They mirror Group_member_info::enum_payload_item_type
  (plugin/group_replication/include/member_info.h); the unit tests check
  that both stay equal. The arbitrator does not include member_info.h because
  it pulls in the server.
*/
namespace member_item {
constexpr uint16_t PIT_HOSTNAME = 1;
constexpr uint16_t PIT_PORT = 2;
constexpr uint16_t PIT_UUID = 3;
constexpr uint16_t PIT_GCS_ID = 4;
constexpr uint16_t PIT_STATUS = 5;
constexpr uint16_t PIT_VERSION = 6;
constexpr uint16_t PIT_WRITE_SET_EXTRACTION_ALGORITHM = 7;
constexpr uint16_t PIT_EXECUTED_GTID = 8;
constexpr uint16_t PIT_RETRIEVED_GTID = 9;
constexpr uint16_t PIT_GTID_ASSIGNMENT_BLOCK_SIZE = 10;
constexpr uint16_t PIT_MEMBER_ROLE = 11;
constexpr uint16_t PIT_CONFIGURATION_FLAGS = 12;
constexpr uint16_t PIT_CONFLICT_DETECTION_ENABLE = 13;
constexpr uint16_t PIT_MEMBER_WEIGHT = 14;
constexpr uint16_t PIT_PERCONA_ARBITRATOR = 0x8001;
}  // namespace member_item

/* Group_member_info_manager_message payload items. */
namespace member_list_item {
constexpr uint16_t PIT_MEMBERS_NUMBER = 1;
constexpr uint16_t PIT_MEMBER_DATA = 2;
}  // namespace member_list_item

/* Values of Group_member_info::Group_member_status / Group_member_role. */
constexpr uint8_t MEMBER_STATUS_ONLINE = 1;
constexpr uint8_t MEMBER_ROLE_SECONDARY = 2;
/* HASH_ALGORITHM_XXHASH64, the only algorithm of 8.4 members. */
constexpr uint16_t WRITE_SET_ALGORITHM_XXHASH64 = 2;
/* group_replication_gtid_assignment_block_size default. */
constexpr uint64_t DEFAULT_GTID_ASSIGNMENT_BLOCK_SIZE = 1000000;

/** What the arbitrator tells the group about itself. */
struct Local_member {
  std::string hostname;
  uint16_t port{0};
  std::string uuid;
  /** Must equal the GCS local member identifier (host:port). */
  std::string gcs_member_id;
  /** Group Replication hex version, e.g. 8.4.13 -> 0x080413. */
  uint32_t version{0};
};

/** What the arbitrator learns about each member from the state exchange. */
struct Member_record {
  std::string uuid;
  std::string gcs_member_id;
  std::string hostname;
  uint16_t port{0};
  uint8_t status{0};
  uint32_t version{0};
  bool arbitrator{false};
  /** The member sent the PIT_PERCONA_ARBITRATOR item. */
  bool arbitrator_capable{false};
};

/**
  Group Replication hex version of a version triplet:
  5.9.30 -> 0x050930 (each decimal digit becomes a hex digit).
*/
uint32_t version_to_hex(unsigned major, unsigned minor, unsigned patch);

/** Hex version of this build (MYSQL_VERSION_ID). */
uint32_t build_version_hex();

/**
  Encode the state-exchange payload of the arbitrator: a
  Group_member_info_manager_message with one member, itself.
*/
std::vector<unsigned char> encode_exchange_data(const Local_member &member);

/**
  Decode a state-exchange payload sent by any member.

  @param      data     payload
  @param      length   payload length
  @param[out] members  decoded members (a member sends info about itself and,
                       for older versions, sometimes about others)

  @return true on malformed data
*/
bool decode_exchange_data(const unsigned char *data, size_t length,
                          std::vector<Member_record> *members);

}  // namespace gr_arbitrator

#endif  // GR_ARBITRATOR_MEMBER_INFO_INCLUDED
