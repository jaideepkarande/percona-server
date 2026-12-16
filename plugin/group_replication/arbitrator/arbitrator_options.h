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

#ifndef GR_ARBITRATOR_OPTIONS_INCLUDED
#define GR_ARBITRATOR_OPTIONS_INCLUDED

#include <cstdint>
#include <string>

class Gcs_interface_parameters;

namespace gr_arbitrator {

/** Process exit codes. They are part of the documented interface. */
enum Exit_code : int {
  EXIT_OK = 0,
  /** Invalid or missing options. */
  EXIT_BAD_OPTIONS = 1,
  /** Could not join the group (error or no view within --join-timeout). */
  EXIT_JOIN_FAILED = 2,
  /**
    The group contains a member that does not support arbitrators, or the
    group moved to a communication protocol this build does not know.
  */
  EXIT_UNSUPPORTED_GROUP = 3,
  /** No data member left in the group, or unreachable for too long. */
  EXIT_NO_DATA_MEMBER = 4,
  /** Expelled from the group and every rejoin attempt failed. */
  EXIT_REJOIN_FAILED = 5,
  /** Another arbitrator already serves the group. Do not restart. */
  EXIT_DUPLICATE_ARBITRATOR = 6
};

/** 128 MiB, the minimum XCom message cache size accepted by GCS. */
constexpr uint64_t MIN_MESSAGE_CACHE_SIZE = 134217728ULL;

struct Arbitrator_options {
  // Required.
  std::string group_name;
  std::string local_address;
  std::string group_seeds;

  // Optional.
  std::string ip_allowlist{"AUTOMATIC"};
  std::string ssl_mode{"DISABLED"};
  std::string ssl_ca;
  std::string ssl_capath;
  std::string ssl_cert;
  std::string ssl_key;
  std::string ssl_cipher;
  std::string ssl_crl;
  std::string ssl_crlpath;
  std::string tls_version{"TLSv1.2,TLSv1.3"};
  std::string tls_ciphersuites;
  bool tls_ciphersuites_set{false};
  std::string ssl_fips_mode{"OFF"};
  uint64_t member_expel_timeout{5};
  uint64_t message_cache_size{MIN_MESSAGE_CACHE_SIZE};
  uint64_t join_timeout{60};
  uint64_t unreachable_majority_timeout{60};
  uint64_t rejoin_tries{3};
  uint64_t rejoin_interval{60};
  /** Grace period before leaving because of a non-capable member. */
  uint64_t unsupported_member_grace{30};
  uint64_t compression_threshold{1000000};
  uint64_t communication_max_message_size{10485760};
  std::string log_file;
  std::string pid_file;
  std::string server_uuid;
  std::string debug_path;
  bool daemon{false};
  bool debug{false};
  bool verbose{false};
  bool help{false};
  bool version{false};
};

/**
  Parse the command line (after load_defaults() merged option files into it).

  @param      argc     argument count
  @param      argv     argument vector
  @param[out] options  parsed options
  @param[out] error    message when parsing or validation fails

  @return true on error
*/
bool parse_options(int argc, char **argv, Arbitrator_options *options,
                   std::string *error);

/**
  Check the parsed options for consistency.

  @return true on error, with error set
*/
bool validate_options(const Arbitrator_options &options, std::string *error);

/**
  Fill the GCS parameters the same way the Group Replication plugin does
  (plugin.cc build_gcs_parameters) for the XCom communication stack.
  An arbitrator never bootstraps a group.

  @param options     validated options
  @param server_uuid uuid of this run of the arbitrator
  @param[out] params the GCS parameters
*/
void build_gcs_parameters(const Arbitrator_options &options,
                          Gcs_interface_parameters &params);

/** Print --help to stdout. */
void print_usage();

/** Option file groups read by load_defaults(). */
extern const char *load_default_groups[];

}  // namespace gr_arbitrator

#endif  // GR_ARBITRATOR_OPTIONS_INCLUDED
