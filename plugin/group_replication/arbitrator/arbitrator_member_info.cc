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

#include "plugin/group_replication/arbitrator/arbitrator_member_info.h"

#include "my_byteorder.h"
#include "mysql_version.h"

namespace gr_arbitrator {

namespace {

/** The arbitrator's own Group_member_info. */
class Arbitrator_member_message final : public Plugin_gcs_message {
 public:
  explicit Arbitrator_member_message(const Local_member &member)
      : Plugin_gcs_message(CT_MEMBER_INFO_MESSAGE), m_member(member) {}

 protected:
  void encode_payload(std::vector<unsigned char> *buffer) const override {
    /*
      Mandatory items, in the order Group_member_info::decode_payload()
      expects them.
    */
    encode_payload_item_string(buffer, member_item::PIT_HOSTNAME,
                               m_member.hostname.c_str(),
                               m_member.hostname.length());
    encode_payload_item_int2(buffer, member_item::PIT_PORT, m_member.port);
    encode_payload_item_string(buffer, member_item::PIT_UUID,
                               m_member.uuid.c_str(), m_member.uuid.length());
    encode_payload_item_string(buffer, member_item::PIT_GCS_ID,
                               m_member.gcs_member_id.c_str(),
                               m_member.gcs_member_id.length());
    encode_payload_item_char(buffer, member_item::PIT_STATUS,
                             static_cast<char>(MEMBER_STATUS_ONLINE));
    encode_payload_item_int4(buffer, member_item::PIT_VERSION,
                             m_member.version);
    encode_payload_item_int2(buffer,
                             member_item::PIT_WRITE_SET_EXTRACTION_ALGORITHM,
                             WRITE_SET_ALGORITHM_XXHASH64);
    // The arbitrator never executes nor retrieves transactions.
    encode_payload_item_string(buffer, member_item::PIT_EXECUTED_GTID, "", 0);
    encode_payload_item_string(buffer, member_item::PIT_RETRIEVED_GTID, "", 0);
    encode_payload_item_int8(buffer,
                             member_item::PIT_GTID_ASSIGNMENT_BLOCK_SIZE,
                             DEFAULT_GTID_ASSIGNMENT_BLOCK_SIZE);
    encode_payload_item_char(buffer, member_item::PIT_MEMBER_ROLE,
                             static_cast<char>(MEMBER_ROLE_SECONDARY));
    encode_payload_item_int4(buffer, member_item::PIT_CONFIGURATION_FLAGS, 0);

    /*
      Optional items. The arbitrator has no server options: everything it
      does not send decodes to a default, and data members do not compare
      an arbitrator's options with theirs. Weight 0 (and a generated UUID
      that sorts last) keeps the election of a member without arbitrator
      support away from the arbitrator.
    */
    encode_payload_item_char(buffer, member_item::PIT_CONFLICT_DETECTION_ENABLE,
                             '0');
    encode_payload_item_int2(buffer, member_item::PIT_MEMBER_WEIGHT, 0);
    encode_payload_item_char(buffer, member_item::PIT_PERCONA_ARBITRATOR, '1');
  }

  void decode_payload(const unsigned char *, const unsigned char *) override {}

 private:
  const Local_member &m_member;
};

/** Group_member_info_manager_message with only the arbitrator. */
class Arbitrator_member_list_message final : public Plugin_gcs_message {
 public:
  explicit Arbitrator_member_list_message(const Local_member &member)
      : Plugin_gcs_message(CT_MEMBER_INFO_MANAGER_MESSAGE), m_member(member) {}

 protected:
  void encode_payload(std::vector<unsigned char> *buffer) const override {
    encode_payload_item_int2(buffer, member_list_item::PIT_MEMBERS_NUMBER, 1);

    std::vector<unsigned char> encoded_member;
    Arbitrator_member_message(m_member).encode(&encoded_member);
    encode_payload_item_type_and_length(
        buffer, member_list_item::PIT_MEMBER_DATA, encoded_member.size());
    buffer->insert(buffer->end(), encoded_member.begin(), encoded_member.end());
  }

  void decode_payload(const unsigned char *, const unsigned char *) override {}

 private:
  const Local_member &m_member;
};

/** Reads one Group_member_info of any member. */
class Member_record_message final : public Plugin_gcs_message {
 public:
  Member_record_message() : Plugin_gcs_message(CT_MEMBER_INFO_MESSAGE) {}

  const Member_record &record() const { return m_record; }

 protected:
  void encode_payload(std::vector<unsigned char> *) const override {}

  void decode_payload(const unsigned char *buffer,
                      const unsigned char *end) override {
    const unsigned char *slider = buffer;
    while (slider < end) {
      if (static_cast<size_t>(end - slider) < WIRE_PAYLOAD_ITEM_HEADER_SIZE) {
        set_error("gr_arbitrator::Member_record_message", __FILE__, __LINE__,
                  "Malformed payload item header");
        return;
      }
      uint16 type = 0;
      unsigned long long length = 0;
      decode_payload_item_type_and_length(&slider, &type, &length);
      if (static_cast<unsigned long long>(end - slider) < length) {
        set_error("gr_arbitrator::Member_record_message", __FILE__, __LINE__,
                  "Malformed payload item length");
        return;
      }
      const char *value = reinterpret_cast<const char *>(slider);
      switch (type) {
        case member_item::PIT_HOSTNAME:
          m_record.hostname.assign(value, length);
          break;
        case member_item::PIT_PORT:
          if (length == 2) m_record.port = uint2korr(slider);
          break;
        case member_item::PIT_UUID:
          m_record.uuid.assign(value, length);
          break;
        case member_item::PIT_GCS_ID:
          m_record.gcs_member_id.assign(value, length);
          break;
        case member_item::PIT_STATUS:
          if (length == 1) m_record.status = *slider;
          break;
        case member_item::PIT_VERSION:
          if (length == 4) m_record.version = uint4korr(slider);
          break;
        case member_item::PIT_PERCONA_ARBITRATOR:
          if (length != 1) {
            set_error("gr_arbitrator::Member_record_message", __FILE__,
                      __LINE__, "Malformed arbitrator item");
            return;
          }
          m_record.arbitrator = (*slider == '1');
          m_record.arbitrator_capable = true;
          break;
        default:
          break;
      }
      slider += length;
    }
    if (m_record.uuid.empty() || m_record.gcs_member_id.empty()) {
      set_error("gr_arbitrator::Member_record_message", __FILE__, __LINE__,
                "Member without uuid or gcs id");
    }
  }

 private:
  Member_record m_record;
};

/** Reads a Group_member_info_manager_message. */
class Member_list_message final : public Plugin_gcs_message {
 public:
  explicit Member_list_message(std::vector<Member_record> *members)
      : Plugin_gcs_message(CT_MEMBER_INFO_MANAGER_MESSAGE),
        m_members(members) {}

 protected:
  void encode_payload(std::vector<unsigned char> *) const override {}

  void decode_payload(const unsigned char *buffer,
                      const unsigned char *end) override {
    const unsigned char *slider = buffer;
    uint16 type = 0;
    uint16 number_of_members = 0;
    if (decode_payload_item_int2(&slider, &type, end, &number_of_members) ||
        type != member_list_item::PIT_MEMBERS_NUMBER) {
      set_error("gr_arbitrator::Member_list_message", __FILE__, __LINE__,
                "Malformed member count");
      return;
    }
    for (uint16 i = 0; i < number_of_members; i++) {
      if (slider > end ||
          static_cast<size_t>(end - slider) < WIRE_PAYLOAD_ITEM_HEADER_SIZE) {
        set_error("gr_arbitrator::Member_list_message", __FILE__, __LINE__,
                  "Malformed member entry");
        return;
      }
      unsigned long long length = 0;
      decode_payload_item_type_and_length(&slider, &type, &length);
      if (type != member_list_item::PIT_MEMBER_DATA ||
          static_cast<unsigned long long>(end - slider) < length) {
        set_error("gr_arbitrator::Member_list_message", __FILE__, __LINE__,
                  "Malformed member entry");
        return;
      }
      Member_record_message member;
      member.decode(slider, length);
      if (member.has_error()) {
        set_error("gr_arbitrator::Member_list_message", __FILE__, __LINE__,
                  "Malformed member data");
        return;
      }
      m_members->push_back(member.record());
      slider += length;
    }
    // Group-wide items (member actions, failover channels) are ignored.
  }

 private:
  std::vector<Member_record> *m_members;
};

}  // namespace

uint32_t version_to_hex(unsigned major, unsigned minor, unsigned patch) {
  const uint32_t v5 = major / 10, v4 = major % 10;
  const uint32_t v3 = minor / 10, v2 = minor % 10;
  const uint32_t v1 = patch / 10, v0 = patch % 10;
  return (v5 << 20) | (v4 << 16) | (v3 << 12) | (v2 << 8) | (v1 << 4) | v0;
}

uint32_t build_version_hex() {
  return version_to_hex(MYSQL_VERSION_ID / 10000,
                        (MYSQL_VERSION_ID / 100) % 100, MYSQL_VERSION_ID % 100);
}

std::vector<unsigned char> encode_exchange_data(const Local_member &member) {
  std::vector<unsigned char> buffer;
  Arbitrator_member_list_message(member).encode(&buffer);
  return buffer;
}

bool decode_exchange_data(const unsigned char *data, size_t length,
                          std::vector<Member_record> *members) {
  if (data == nullptr || length == 0) return true;
  Plugin_gcs_message::enum_cargo_type cargo_type =
      Plugin_gcs_message::CT_UNKNOWN;
  if (Plugin_gcs_message::get_cargo_type(data, length, &cargo_type) ||
      cargo_type != Plugin_gcs_message::CT_MEMBER_INFO_MANAGER_MESSAGE)
    return true;

  std::vector<Member_record> decoded;
  Member_list_message message(&decoded);
  message.decode(data, length);
  if (message.has_error()) return true;
  members->insert(members->end(), decoded.begin(), decoded.end());
  return false;
}

}  // namespace gr_arbitrator
