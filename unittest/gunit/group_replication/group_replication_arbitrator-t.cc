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

#include <gtest/gtest.h>

#include <map>
#include <string>
#include <vector>

#include "plugin/group_replication/arbitrator/arbitrator_member_info.h"
#include "plugin/group_replication/arbitrator/arbitrator_options.h"
#include "plugin/group_replication/arbitrator/arbitrator_view.h"
#include "plugin/group_replication/include/member_info.h"
#include "plugin/group_replication/libmysqlgcs/include/mysql/gcs/gcs_interface.h"

namespace gr_arbitrator_unittest {

using gr_arbitrator::Arbitrator_options;
using gr_arbitrator::Member_record;
using gr_arbitrator::View_decision;
using gr_arbitrator::View_input;

// The arbitrator's copy of the wire ids must match the plugin's.
static_assert(gr_arbitrator::member_item::PIT_HOSTNAME ==
              Group_member_info::PIT_HOSTNAME);
static_assert(gr_arbitrator::member_item::PIT_PORT ==
              Group_member_info::PIT_PORT);
static_assert(gr_arbitrator::member_item::PIT_UUID ==
              Group_member_info::PIT_UUID);
static_assert(gr_arbitrator::member_item::PIT_GCS_ID ==
              Group_member_info::PIT_GCS_ID);
static_assert(gr_arbitrator::member_item::PIT_STATUS ==
              Group_member_info::PIT_STATUS);
static_assert(gr_arbitrator::member_item::PIT_VERSION ==
              Group_member_info::PIT_VERSION);
static_assert(gr_arbitrator::member_item::PIT_WRITE_SET_EXTRACTION_ALGORITHM ==
              Group_member_info::PIT_WRITE_SET_EXTRACTION_ALGORITHM);
static_assert(gr_arbitrator::member_item::PIT_EXECUTED_GTID ==
              Group_member_info::PIT_EXECUTED_GTID);
static_assert(gr_arbitrator::member_item::PIT_RETRIEVED_GTID ==
              Group_member_info::PIT_RETRIEVED_GTID);
static_assert(gr_arbitrator::member_item::PIT_GTID_ASSIGNMENT_BLOCK_SIZE ==
              Group_member_info::PIT_GTID_ASSIGNMENT_BLOCK_SIZE);
static_assert(gr_arbitrator::member_item::PIT_MEMBER_ROLE ==
              Group_member_info::PIT_MEMBER_ROLE);
static_assert(gr_arbitrator::member_item::PIT_CONFIGURATION_FLAGS ==
              Group_member_info::PIT_CONFIGURATION_FLAGS);
static_assert(gr_arbitrator::member_item::PIT_CONFLICT_DETECTION_ENABLE ==
              Group_member_info::PIT_CONFLICT_DETECTION_ENABLE);
static_assert(gr_arbitrator::member_item::PIT_MEMBER_WEIGHT ==
              Group_member_info::PIT_MEMBER_WEIGHT);
static_assert(gr_arbitrator::member_item::PIT_PERCONA_ARBITRATOR ==
              Group_member_info::PIT_PERCONA_ARBITRATOR);
static_assert(gr_arbitrator::member_list_item::PIT_MEMBERS_NUMBER ==
              Group_member_info_manager_message::PIT_MEMBERS_NUMBER);
static_assert(gr_arbitrator::member_list_item::PIT_MEMBER_DATA ==
              Group_member_info_manager_message::PIT_MEMBER_DATA);
static_assert(gr_arbitrator::MEMBER_STATUS_ONLINE ==
              Group_member_info::MEMBER_ONLINE);
static_assert(gr_arbitrator::MEMBER_ROLE_SECONDARY ==
              Group_member_info::MEMBER_ROLE_SECONDARY);
static_assert(gr_arbitrator::WRITE_SET_ALGORITHM_XXHASH64 ==
              Group_member_info::HASH_ALGORITHM_XXHASH64);

/* ---------------------------------------------------------------------- */
/* Member-info codec, cross-checked against the plugin's own codec.        */
/* ---------------------------------------------------------------------- */

class ArbitratorCodecTest : public ::testing::Test {
 protected:
  void SetUp() override {
    m_local.hostname = "arbiter-host";
    m_local.port = 33061;
    m_local.uuid = "00000000-0000-0000-0000-000000000001";
    m_local.gcs_member_id = "arbiter-host:33061";
    m_local.version = gr_arbitrator::version_to_hex(8, 4, 13);

    Member_version version(0x080413);
    m_data_member = new Group_member_info(
        "data-host", 3306, "11111111-1111-1111-1111-111111111111", 2,
        "data-host:33061", Group_member_info::MEMBER_ONLINE, version, 1000000,
        Group_member_info::MEMBER_ROLE_PRIMARY, true, false, 50, 0, false,
        "DEFAULT", "AUTOMATIC", false, PSI_NOT_INSTRUMENTED);
    m_manager =
        new Group_member_info_manager(m_data_member, PSI_NOT_INSTRUMENTED);
  }

  void TearDown() override {
    delete m_manager;
    delete m_data_member;
  }

  gr_arbitrator::Local_member m_local;
  Group_member_info *m_data_member{nullptr};
  Group_member_info_manager *m_manager{nullptr};
};

TEST_F(ArbitratorCodecTest, VersionToHex) {
  EXPECT_EQ(0x050930u, gr_arbitrator::version_to_hex(5, 9, 30));
  EXPECT_EQ(0x080413u, gr_arbitrator::version_to_hex(8, 4, 13));
  EXPECT_EQ(0x090700u, gr_arbitrator::version_to_hex(9, 7, 0));
}

TEST_F(ArbitratorCodecTest, PluginDecodesArbitratorPayload) {
  const std::vector<unsigned char> encoded =
      gr_arbitrator::encode_exchange_data(m_local);

  Group_member_info_list *members =
      m_manager->decode(encoded.data(), encoded.size());
  ASSERT_NE(nullptr, members);
  ASSERT_EQ(1u, members->size());

  Group_member_info *member = members->front();
  EXPECT_TRUE(member->is_arbitrator());
  EXPECT_TRUE(member->is_arbitrator_capable());
  EXPECT_EQ("arbiter-host", member->get_hostname());
  EXPECT_EQ(33061u, member->get_port());
  EXPECT_EQ(m_local.uuid, member->get_uuid());
  EXPECT_EQ(m_local.gcs_member_id, member->get_gcs_member_id().get_member_id());
  EXPECT_EQ(Group_member_info::MEMBER_ONLINE, member->get_recovery_status());
  EXPECT_EQ(0x080413u, member->get_member_version().get_version());
  EXPECT_EQ("", member->get_gtid_executed());
  EXPECT_EQ("", member->get_gtid_retrieved());
  EXPECT_EQ(Group_member_info::MEMBER_ROLE_SECONDARY, member->get_role());
  EXPECT_EQ(0u, member->get_member_weight());
  EXPECT_FALSE(member->is_conflict_detection_enabled());
  // Not sent: the data members must skip the comparison.
  EXPECT_EQ(DEFAULT_NOT_RECEIVED_LOWER_CASE_TABLE_NAMES,
            member->get_lower_case_table_names());
  EXPECT_STREQ("ARBITRATOR", member->get_member_role_string());

  for (Group_member_info *m : *members) delete m;
  delete members;
}

TEST_F(ArbitratorCodecTest, ArbitratorDecodesPluginPayload) {
  Group_member_info arbitrator(*m_data_member);
  arbitrator.set_arbitrator(true);

  std::vector<unsigned char> encoded;
  Group_member_info_manager_message message(
      new Group_member_info(*m_data_member));
  message.encode(&encoded);

  std::vector<Member_record> records;
  ASSERT_FALSE(gr_arbitrator::decode_exchange_data(encoded.data(),
                                                   encoded.size(), &records));
  ASSERT_EQ(1u, records.size());
  EXPECT_EQ("11111111-1111-1111-1111-111111111111", records[0].uuid);
  EXPECT_EQ("data-host:33061", records[0].gcs_member_id);
  EXPECT_EQ("data-host", records[0].hostname);
  EXPECT_EQ(3306u, records[0].port);
  EXPECT_EQ(Group_member_info::MEMBER_ONLINE, records[0].status);
  EXPECT_EQ(0x080413u, records[0].version);
  EXPECT_FALSE(records[0].arbitrator);
  EXPECT_TRUE(records[0].arbitrator_capable);

  // An arbitrator encoded by the plugin codec is recognised too.
  std::vector<unsigned char> encoded_arbitrator;
  Group_member_info_manager_message arbitrator_message(
      new Group_member_info(arbitrator));
  arbitrator_message.encode(&encoded_arbitrator);
  records.clear();
  ASSERT_FALSE(gr_arbitrator::decode_exchange_data(
      encoded_arbitrator.data(), encoded_arbitrator.size(), &records));
  ASSERT_EQ(1u, records.size());
  EXPECT_TRUE(records[0].arbitrator);
}

TEST_F(ArbitratorCodecTest, ArbitratorDecodesItsOwnPayload) {
  const std::vector<unsigned char> encoded =
      gr_arbitrator::encode_exchange_data(m_local);
  std::vector<Member_record> records;
  ASSERT_FALSE(gr_arbitrator::decode_exchange_data(encoded.data(),
                                                   encoded.size(), &records));
  ASSERT_EQ(1u, records.size());
  EXPECT_TRUE(records[0].arbitrator);
  EXPECT_TRUE(records[0].arbitrator_capable);
  EXPECT_EQ(m_local.gcs_member_id, records[0].gcs_member_id);
}

#ifndef NDEBUG
TEST_F(ArbitratorCodecTest, MemberWithoutArbitratorItemIsNotCapable) {
  // A member of a version that does not know arbitrators.
  auto *old_member = new Group_member_info(*m_data_member);
  old_member->m_skip_encode_arbitrator = true;
  Group_member_info_manager_message message(old_member);  // takes ownership
  std::vector<unsigned char> encoded;
  message.encode(&encoded);

  std::vector<Member_record> records;
  ASSERT_FALSE(gr_arbitrator::decode_exchange_data(encoded.data(),
                                                   encoded.size(), &records));
  ASSERT_EQ(1u, records.size());
  EXPECT_FALSE(records[0].arbitrator);
  EXPECT_FALSE(records[0].arbitrator_capable);
}
#endif

TEST_F(ArbitratorCodecTest, MalformedPayloadIsRejected) {
  std::vector<unsigned char> encoded =
      gr_arbitrator::encode_exchange_data(m_local);
  std::vector<Member_record> records;
  // Truncated.
  EXPECT_TRUE(gr_arbitrator::decode_exchange_data(
      encoded.data(), encoded.size() / 2, &records));
  // Empty.
  EXPECT_TRUE(gr_arbitrator::decode_exchange_data(nullptr, 0, &records));
  // Wrong cargo type: a single member info, not a member list.
  Group_member_info single(*m_data_member);
  std::vector<unsigned char> single_encoded;
  single.encode(&single_encoded);
  EXPECT_TRUE(gr_arbitrator::decode_exchange_data(
      single_encoded.data(), single_encoded.size(), &records));
  EXPECT_TRUE(records.empty());
}

/* ---------------------------------------------------------------------- */
/* Options.                                                                */
/* ---------------------------------------------------------------------- */

class ArbitratorOptionsTest : public ::testing::Test {
 protected:
  bool parse(std::vector<std::string> args, Arbitrator_options *options,
             std::string *error) {
    args.insert(args.begin(), "mysql-gr-arbitrator");
    // Keep the strings alive and in place while argv points into them.
    m_storage = std::move(args);
    std::vector<char *> argv;
    for (std::string &arg : m_storage) argv.push_back(arg.data());
    return gr_arbitrator::parse_options(static_cast<int>(argv.size()),
                                        argv.data(), options, error);
  }

  std::vector<std::string> required() {
    return {"--group-name=aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa",
            "--local-address=127.0.0.1:33063",
            "--group-seeds=127.0.0.1:33061,127.0.0.1:33062"};
  }

  std::vector<std::string> m_storage;
};

TEST_F(ArbitratorOptionsTest, RequiredOptionsAndDefaults) {
  Arbitrator_options options;
  std::string error;
  ASSERT_FALSE(parse(required(), &options, &error)) << error;
  EXPECT_EQ("aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa", options.group_name);
  EXPECT_EQ("127.0.0.1:33063", options.local_address);
  EXPECT_EQ("DISABLED", options.ssl_mode);
  EXPECT_EQ(5u, options.member_expel_timeout);
  EXPECT_EQ(gr_arbitrator::MIN_MESSAGE_CACHE_SIZE, options.message_cache_size);
  EXPECT_EQ(60u, options.join_timeout);
  EXPECT_EQ(60u, options.unreachable_majority_timeout);
  EXPECT_EQ(3u, options.rejoin_tries);
  EXPECT_FALSE(options.daemon);
  EXPECT_FALSE(options.tls_ciphersuites_set);
}

TEST_F(ArbitratorOptionsTest, MissingRequiredOptions) {
  for (size_t skip = 0; skip < 3; skip++) {
    std::vector<std::string> args = required();
    args.erase(args.begin() + skip);
    Arbitrator_options options;
    std::string error;
    EXPECT_TRUE(parse(args, &options, &error));
    EXPECT_NE(std::string::npos, error.find("is required")) << error;
  }
}

TEST_F(ArbitratorOptionsTest, InvalidValues) {
  const std::vector<std::string> bad = {
      "--group-name=not-a-uuid",
      "--local-address=127.0.0.1",
      "--local-address=127.0.0.1:0",
      "--local-address=127.0.0.1:70000",
      "--ssl-mode=SOMETIMES",
      "--ssl-fips-mode=MAYBE",
      "--message-cache-size=1048576",
      "--join-timeout=0",
      "--server-uuid=xyz",
      "--server-uuid=aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa",
      "unexpected-argument"};
  for (const std::string &arg : bad) {
    std::vector<std::string> args = required();
    args.push_back(arg);
    Arbitrator_options options;
    std::string error;
    EXPECT_TRUE(parse(args, &options, &error)) << arg;
    EXPECT_FALSE(error.empty()) << arg;
  }
}

TEST_F(ArbitratorOptionsTest, ValuesAreNormalised) {
  std::vector<std::string> args = required();
  args.push_back("--ssl-mode=required");
  args.push_back("--tls-ciphersuites=");
  args.push_back("--server-uuid=00000000-0000-0000-0000-000000000001");
  Arbitrator_options options;
  std::string error;
  ASSERT_FALSE(parse(args, &options, &error)) << error;
  EXPECT_EQ("REQUIRED", options.ssl_mode);
  EXPECT_TRUE(options.tls_ciphersuites_set);
  EXPECT_EQ("", options.tls_ciphersuites);
  EXPECT_EQ("00000000-0000-0000-0000-000000000001", options.server_uuid);
}

TEST_F(ArbitratorOptionsTest, GcsParameters) {
  Arbitrator_options options;
  std::string error;
  std::vector<std::string> args = required();
  args.push_back("--ip-allowlist=127.0.0.1/8");
  ASSERT_FALSE(parse(args, &options, &error)) << error;

  Gcs_interface_parameters params;
  gr_arbitrator::build_gcs_parameters(options, params);
  EXPECT_EQ("false", *params.get_parameter("bootstrap_group"));
  EXPECT_EQ("aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa",
            *params.get_parameter("group_name"));
  EXPECT_EQ("127.0.0.1:33063", *params.get_parameter("local_node"));
  EXPECT_EQ("127.0.0.1:33061,127.0.0.1:33062",
            *params.get_parameter("peer_nodes"));
  EXPECT_EQ("0", *params.get_parameter("communication_stack"));
  EXPECT_EQ("127.0.0.1/8", *params.get_parameter("ip_allowlist"));
  EXPECT_EQ("DISABLED", *params.get_parameter("ssl_mode"));
  EXPECT_EQ(nullptr, params.get_parameter("server_key_file"));
  // No debug trace file unless asked.
  EXPECT_EQ(nullptr, params.get_parameter("communication_debug_file"));

  // With TLS the two parameters GCS reads without default are present.
  options.ssl_mode = "VERIFY_CA";
  Gcs_interface_parameters tls_params;
  gr_arbitrator::build_gcs_parameters(options, tls_params);
  EXPECT_NE(nullptr, tls_params.get_parameter("xcom_ssl_socket_timeout"));
  EXPECT_NE(nullptr, tls_params.get_parameter("xcom_ssl_accept_retries"));
  // Unset files are left out: GCS takes an empty ca_file as "given" and then
  // refuses the default CA locations.
  EXPECT_EQ(nullptr, tls_params.get_parameter("ca_file"));
  EXPECT_EQ(nullptr, tls_params.get_parameter("server_key_file"));
  EXPECT_EQ(nullptr, tls_params.get_parameter("cipher"));

  options.ssl_ca = "/certs/ca.pem";
  options.ssl_cert = "/certs/cert.pem";
  options.ssl_key = "/certs/key.pem";
  Gcs_interface_parameters file_params;
  gr_arbitrator::build_gcs_parameters(options, file_params);
  EXPECT_EQ("/certs/ca.pem", *file_params.get_parameter("ca_file"));
  EXPECT_EQ("/certs/cert.pem", *file_params.get_parameter("server_cert_file"));
  EXPECT_EQ("/certs/cert.pem", *file_params.get_parameter("client_cert_file"));
  EXPECT_EQ("/certs/key.pem", *file_params.get_parameter("server_key_file"));
  EXPECT_EQ("/certs/key.pem", *file_params.get_parameter("client_key_file"));

  // AUTOMATIC allowlist is left to GCS.
  options.ip_allowlist = "AUTOMATIC";
  Gcs_interface_parameters auto_params;
  gr_arbitrator::build_gcs_parameters(options, auto_params);
  EXPECT_EQ(nullptr, auto_params.get_parameter("ip_allowlist"));
}

/* ---------------------------------------------------------------------- */
/* View rules.                                                             */
/* ---------------------------------------------------------------------- */

Member_record data_member(const std::string &id, const std::string &uuid,
                          bool capable = true) {
  Member_record record;
  record.gcs_member_id = id;
  record.uuid = uuid;
  record.arbitrator_capable = capable;
  return record;
}

Member_record arbitrator(const std::string &id, const std::string &uuid) {
  Member_record record = data_member(id, uuid);
  record.arbitrator = true;
  return record;
}

View_input view_of(const std::vector<Member_record> &records,
                   const std::vector<std::string> &joined,
                   const std::string &self) {
  View_input view;
  for (const Member_record &record : records) {
    view.members.push_back(record.gcs_member_id);
    view.known[record.gcs_member_id] = record;
  }
  view.joined = joined;
  view.self = self;
  return view;
}

TEST(ArbitratorViewTest, TwoDataMembersAndArbitratorStays) {
  const View_decision decision = gr_arbitrator::evaluate_view(view_of(
      {data_member("d1", "u1"), data_member("d2", "u2"), arbitrator("a", "ua")},
      {"a"}, "a"));
  EXPECT_FALSE(decision.leave);
  EXPECT_EQ(2u, decision.data_members);
  EXPECT_EQ(1u, decision.arbitrators);
  EXPECT_TRUE(decision.unsupported_members.empty());
}

TEST(ArbitratorViewTest, NoDataMemberLeaves) {
  const View_decision decision =
      gr_arbitrator::evaluate_view(view_of({arbitrator("a", "ua")}, {}, "a"));
  EXPECT_TRUE(decision.leave);
  EXPECT_EQ(gr_arbitrator::EXIT_NO_DATA_MEMBER, decision.exit_code);
}

TEST(ArbitratorViewTest, UnknownMemberCountsAsDataMember) {
  View_input view = view_of({arbitrator("a", "ua")}, {}, "a");
  view.members.push_back("d1");  // no info known for d1
  EXPECT_FALSE(gr_arbitrator::evaluate_view(view).leave);
}

TEST(ArbitratorViewTest, NewcomerArbitratorYieldsEvenWithLowerUuid) {
  const std::vector<Member_record> members = {
      data_member("d1", "u1"), data_member("d2", "u2"),
      arbitrator("a1", "ffffffff-0000-0000-0000-000000000000"),
      arbitrator("a2", "00000000-0000-0000-0000-000000000000")};
  // a2 is the newcomer: it leaves although its uuid is lower.
  View_decision newcomer =
      gr_arbitrator::evaluate_view(view_of(members, {"a2"}, "a2"));
  EXPECT_TRUE(newcomer.leave);
  EXPECT_EQ(gr_arbitrator::EXIT_DUPLICATE_ARBITRATOR, newcomer.exit_code);
  // a1 is established: it stays.
  View_decision established =
      gr_arbitrator::evaluate_view(view_of(members, {"a2"}, "a1"));
  EXPECT_FALSE(established.leave);
}

TEST(ArbitratorViewTest, NewcomerYieldsOnItsFirstView) {
  /*
    On a member's first view GCS reports every member as joined, so the
    newcomer cannot tell the established arbitrator from a co-joiner.
  */
  const std::vector<Member_record> members = {
      data_member("d1", "u1"), data_member("d2", "u2"),
      arbitrator("a1", "ffffffff-0000-0000-0000-000000000000"),
      arbitrator("a2", "00000000-0000-0000-0000-000000000000")};
  View_input view = view_of(members, {"d1", "d2", "a1", "a2"}, "a2");
  view.first_view = true;
  const View_decision newcomer = gr_arbitrator::evaluate_view(view);
  EXPECT_TRUE(newcomer.leave);
  EXPECT_EQ(gr_arbitrator::EXIT_DUPLICATE_ARBITRATOR, newcomer.exit_code);
}

TEST(ArbitratorViewTest, ArbitratorsJoiningTogetherKeepLowestUuid) {
  const std::vector<Member_record> members = {
      data_member("d1", "u1"), data_member("d2", "u2"),
      arbitrator("a1", "bbbbbbbb-0000-0000-0000-000000000000"),
      arbitrator("a2", "aaaaaaaa-0000-0000-0000-000000000000")};
  EXPECT_TRUE(
      gr_arbitrator::evaluate_view(view_of(members, {"a1", "a2"}, "a1")).leave);
  EXPECT_FALSE(
      gr_arbitrator::evaluate_view(view_of(members, {"a1", "a2"}, "a2")).leave);
}

TEST(ArbitratorViewTest, UnsupportedMemberWhenJoiningLeaves) {
  const View_decision decision = gr_arbitrator::evaluate_view(
      view_of({data_member("d1", "u1", false), data_member("d2", "u2"),
               arbitrator("a", "ua")},
              {"a"}, "a"));
  EXPECT_TRUE(decision.leave);
  EXPECT_EQ(gr_arbitrator::EXIT_UNSUPPORTED_GROUP, decision.exit_code);
}

TEST(ArbitratorViewTest, UnsupportedMemberLaterStartsGrace) {
  const View_decision decision = gr_arbitrator::evaluate_view(
      view_of({data_member("d1", "u1"), data_member("d2", "u2", false),
               arbitrator("a", "ua")},
              {"d2"}, "a"));
  EXPECT_FALSE(decision.leave);
  ASSERT_EQ(1u, decision.unsupported_members.size());
  EXPECT_EQ("u2", *decision.unsupported_members.begin());
}

TEST(ArbitratorViewTest, UuidUsedByAnotherMemberLeaves) {
  // The arbitrator was given a data member's server_uuid.
  const View_decision decision = gr_arbitrator::evaluate_view(view_of(
      {data_member("d1", "u1"), data_member("d2", "u2"), arbitrator("a", "u1")},
      {"a"}, "a"));
  EXPECT_TRUE(decision.leave);
  EXPECT_EQ(gr_arbitrator::EXIT_BAD_OPTIONS, decision.exit_code);
  EXPECT_NE(std::string::npos, decision.reason.find("u1"));
}

TEST(ArbitratorViewTest, CutOffFromDataMembers) {
  std::map<std::string, Member_record> known = {{"d1", data_member("d1", "u1")},
                                                {"d2", data_member("d2", "u2")},
                                                {"a", arbitrator("a", "ua")}};
  const std::vector<std::string> members = {"d1", "d2", "a"};
  // Both data members unreachable: minority and cut off.
  EXPECT_TRUE(gr_arbitrator::is_cut_off_from_data_members(members, {"d1", "d2"},
                                                          known));
  // One data member unreachable: still in the majority.
  EXPECT_FALSE(
      gr_arbitrator::is_cut_off_from_data_members(members, {"d1"}, known));
  // Nothing unreachable.
  EXPECT_FALSE(gr_arbitrator::is_cut_off_from_data_members(members, {}, known));

  // 4 data members, 2 unreachable, arbitrator still reaches 2: majority holds
  // (3 of 5).
  known["d3"] = data_member("d3", "u3");
  known["d4"] = data_member("d4", "u4");
  const std::vector<std::string> five = {"d1", "d2", "d3", "d4", "a"};
  EXPECT_FALSE(
      gr_arbitrator::is_cut_off_from_data_members(five, {"d1", "d2"}, known));
  // 3 unreachable: minority, but d4 is still reachable: not cut off.
  EXPECT_FALSE(gr_arbitrator::is_cut_off_from_data_members(
      five, {"d1", "d2", "d3"}, known));
}

}  // namespace gr_arbitrator_unittest
