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

#include "plugin/group_replication/arbitrator/arbitrator_options.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

#include "my_getopt.h"
#include "mysql_version.h"
#include "plugin/group_replication/libmysqlgcs/include/mysql/gcs/gcs_interface.h"
#include "plugin/group_replication/libmysqlgcs/src/bindings/xcom/xcom/network/include/network_provider.h"

namespace gr_arbitrator {

const char *load_default_groups[] = {"mysql-gr-arbitrator", nullptr};

namespace {

/*
  my_getopt keeps option values in variables it owns. They are copied into
  Arbitrator_options after parsing, so callers only see the struct.
*/
char *opt_group_name = nullptr;
char *opt_local_address = nullptr;
char *opt_group_seeds = nullptr;
char *opt_ip_allowlist = nullptr;
char *opt_ssl_mode = nullptr;
char *opt_ssl_ca = nullptr;
char *opt_ssl_capath = nullptr;
char *opt_ssl_cert = nullptr;
char *opt_ssl_key = nullptr;
char *opt_ssl_cipher = nullptr;
char *opt_ssl_crl = nullptr;
char *opt_ssl_crlpath = nullptr;
char *opt_tls_version = nullptr;
char *opt_tls_ciphersuites = nullptr;
char *opt_ssl_fips_mode = nullptr;
char *opt_log_file = nullptr;
char *opt_pid_file = nullptr;
char *opt_server_uuid = nullptr;
char *opt_debug_path = nullptr;
ulonglong opt_member_expel_timeout = 0;
ulonglong opt_message_cache_size = 0;
ulonglong opt_join_timeout = 0;
ulonglong opt_unreachable_majority_timeout = 0;
ulonglong opt_rejoin_tries = 0;
ulonglong opt_rejoin_interval = 0;
ulonglong opt_unsupported_member_grace = 0;
ulonglong opt_compression_threshold = 0;
ulonglong opt_max_message_size = 0;
bool opt_daemon = false;
bool opt_debug = false;
bool opt_verbose = false;
bool opt_help = false;
bool opt_version = false;
bool opt_tls_ciphersuites_set = false;

enum { OPT_TLS_CIPHERSUITES = 256 };

/*
  Numeric options use min_value 0 and no clamping by my_getopt: the
  arbitrator validates the values itself so that a bad value is an error and
  not silently adjusted.
*/
struct my_option arbitrator_options[] = {
    {"help", '?', "Display this help and exit.", &opt_help, &opt_help, nullptr,
     GET_BOOL, NO_ARG, 0, 0, 0, nullptr, 0, nullptr},
    {"version", 'V', "Output version information and exit.", &opt_version,
     &opt_version, nullptr, GET_BOOL, NO_ARG, 0, 0, 0, nullptr, 0, nullptr},
    {"group-name", 0,
     "Name (UUID) of the group to arbitrate. Same value as "
     "group_replication_group_name on the data members. Required.",
     &opt_group_name, &opt_group_name, nullptr, GET_STR, REQUIRED_ARG, 0, 0, 0,
     nullptr, 0, nullptr},
    {"local-address", 0,
     "host:port the arbitrator listens on for group communication. Required.",
     &opt_local_address, &opt_local_address, nullptr, GET_STR, REQUIRED_ARG, 0,
     0, 0, nullptr, 0, nullptr},
    {"group-seeds", 0,
     "Comma separated host:port list of group members to contact. Required.",
     &opt_group_seeds, &opt_group_seeds, nullptr, GET_STR, REQUIRED_ARG, 0, 0,
     0, nullptr, 0, nullptr},
    {"ip-allowlist", 0,
     "Hosts allowed to connect (same syntax as "
     "group_replication_ip_allowlist).",
     &opt_ip_allowlist, &opt_ip_allowlist, nullptr, GET_STR, REQUIRED_ARG,
     reinterpret_cast<longlong>("AUTOMATIC"), 0, 0, nullptr, 0, nullptr},
    {"ssl-mode", 0,
     "Group communication TLS: DISABLED, REQUIRED, VERIFY_CA or "
     "VERIFY_IDENTITY. Must match group_replication_ssl_mode.",
     &opt_ssl_mode, &opt_ssl_mode, nullptr, GET_STR, REQUIRED_ARG,
     reinterpret_cast<longlong>("DISABLED"), 0, 0, nullptr, 0, nullptr},
    {"ssl-ca", 0, "CA file.", &opt_ssl_ca, &opt_ssl_ca, nullptr, GET_STR,
     REQUIRED_ARG, 0, 0, 0, nullptr, 0, nullptr},
    {"ssl-capath", 0, "CA directory.", &opt_ssl_capath, &opt_ssl_capath,
     nullptr, GET_STR, REQUIRED_ARG, 0, 0, 0, nullptr, 0, nullptr},
    {"ssl-cert", 0, "Certificate file.", &opt_ssl_cert, &opt_ssl_cert, nullptr,
     GET_STR, REQUIRED_ARG, 0, 0, 0, nullptr, 0, nullptr},
    {"ssl-key", 0, "Private key file.", &opt_ssl_key, &opt_ssl_key, nullptr,
     GET_STR, REQUIRED_ARG, 0, 0, 0, nullptr, 0, nullptr},
    {"ssl-cipher", 0, "Allowed TLS 1.2 ciphers.", &opt_ssl_cipher,
     &opt_ssl_cipher, nullptr, GET_STR, REQUIRED_ARG, 0, 0, 0, nullptr, 0,
     nullptr},
    {"ssl-crl", 0, "Certificate revocation list file.", &opt_ssl_crl,
     &opt_ssl_crl, nullptr, GET_STR, REQUIRED_ARG, 0, 0, 0, nullptr, 0,
     nullptr},
    {"ssl-crlpath", 0, "Certificate revocation list directory.",
     &opt_ssl_crlpath, &opt_ssl_crlpath, nullptr, GET_STR, REQUIRED_ARG, 0, 0,
     0, nullptr, 0, nullptr},
    {"tls-version", 0, "Allowed TLS protocols.", &opt_tls_version,
     &opt_tls_version, nullptr, GET_STR, REQUIRED_ARG,
     reinterpret_cast<longlong>("TLSv1.2,TLSv1.3"), 0, 0, nullptr, 0, nullptr},
    {"tls-ciphersuites", OPT_TLS_CIPHERSUITES,
     "Allowed TLS 1.3 ciphersuites (default: the OpenSSL default).",
     &opt_tls_ciphersuites, &opt_tls_ciphersuites, nullptr, GET_STR,
     REQUIRED_ARG, 0, 0, 0, nullptr, 0, nullptr},
    {"ssl-fips-mode", 0, "OFF, ON or STRICT.", &opt_ssl_fips_mode,
     &opt_ssl_fips_mode, nullptr, GET_STR, REQUIRED_ARG,
     reinterpret_cast<longlong>("OFF"), 0, 0, nullptr, 0, nullptr},
    {"member-expel-timeout", 0,
     "Seconds to wait before expelling a suspected member. Use the value of "
     "group_replication_member_expel_timeout of the data members.",
     &opt_member_expel_timeout, &opt_member_expel_timeout, nullptr, GET_ULL,
     REQUIRED_ARG, 5, 0, 3600, nullptr, 0, nullptr},
    {"message-cache-size", 0,
     "Maximum memory for the group communication message cache, in bytes. "
     "Minimum and default 134217728 (128 MiB).",
     &opt_message_cache_size, &opt_message_cache_size, nullptr, GET_ULL,
     REQUIRED_ARG, static_cast<longlong>(MIN_MESSAGE_CACHE_SIZE), 0, ~0ULL,
     nullptr, 0, nullptr},
    {"join-timeout", 0,
     "Seconds to wait for the first view after joining before giving up.",
     &opt_join_timeout, &opt_join_timeout, nullptr, GET_ULL, REQUIRED_ARG, 60,
     0, 31536000, nullptr, 0, nullptr},
    {"unreachable-majority-timeout", 0,
     "Seconds to wait, while in a minority with every data member "
     "unreachable, before leaving the group. 0 waits forever.",
     &opt_unreachable_majority_timeout, &opt_unreachable_majority_timeout,
     nullptr, GET_ULL, REQUIRED_ARG, 60, 0, 31536000, nullptr, 0, nullptr},
    {"rejoin-tries", 0,
     "How many times to rejoin after being expelled before exiting.",
     &opt_rejoin_tries, &opt_rejoin_tries, nullptr, GET_ULL, REQUIRED_ARG, 3, 0,
     2016, nullptr, 0, nullptr},
    {"rejoin-interval", 0, "Seconds between rejoin attempts.",
     &opt_rejoin_interval, &opt_rejoin_interval, nullptr, GET_ULL, REQUIRED_ARG,
     60, 0, 3600, nullptr, 0, nullptr},
    {"unsupported-member-grace", 0,
     "Seconds a member without arbitrator support may stay in the group "
     "before the arbitrator leaves.",
     &opt_unsupported_member_grace, &opt_unsupported_member_grace, nullptr,
     GET_ULL, REQUIRED_ARG, 30, 0, 3600, nullptr, 0, nullptr},
    {"compression-threshold", 0,
     "Same as group_replication_compression_threshold (0 disables).",
     &opt_compression_threshold, &opt_compression_threshold, nullptr, GET_ULL,
     REQUIRED_ARG, 1000000, 0, 4294967295ULL, nullptr, 0, nullptr},
    {"communication-max-message-size", 0,
     "Same as group_replication_communication_max_message_size "
     "(0 disables fragmentation).",
     &opt_max_message_size, &opt_max_message_size, nullptr, GET_ULL,
     REQUIRED_ARG, 10485760, 0, 1073741824ULL, nullptr, 0, nullptr},
    {"log-file", 0, "Log file (default: stderr).", &opt_log_file, &opt_log_file,
     nullptr, GET_STR, REQUIRED_ARG, 0, 0, 0, nullptr, 0, nullptr},
    {"pid-file", 0, "Write the process id to this file.", &opt_pid_file,
     &opt_pid_file, nullptr, GET_STR, REQUIRED_ARG, 0, 0, 0, nullptr, 0,
     nullptr},
    {"server-uuid", 0,
     "Member UUID to use (default: a new random UUID on every start).",
     &opt_server_uuid, &opt_server_uuid, nullptr, GET_STR, REQUIRED_ARG, 0, 0,
     0, nullptr, 0, nullptr},
    {"daemon", 'D', "Run in the background.", &opt_daemon, &opt_daemon, nullptr,
     GET_BOOL, NO_ARG, 0, 0, 0, nullptr, 0, nullptr},
    {"verbose", 'v', "Log debug-level messages.", &opt_verbose, &opt_verbose,
     nullptr, GET_BOOL, NO_ARG, 0, 0, 0, nullptr, 0, nullptr},
    {"debug", 0,
     "Write the group communication debug trace (GCS_DEBUG_TRACE) to "
     "--debug-path.",
     &opt_debug, &opt_debug, nullptr, GET_BOOL, NO_ARG, 0, 0, 0, nullptr, 0,
     nullptr},
    {"debug-path", 0, "Directory of the debug trace (default: current).",
     &opt_debug_path, &opt_debug_path, nullptr, GET_STR, REQUIRED_ARG,
     reinterpret_cast<longlong>("."), 0, 0, nullptr, 0, nullptr},
    {nullptr, 0, nullptr, nullptr, nullptr, nullptr, GET_NO_ARG, NO_ARG, 0, 0,
     0, nullptr, 0, nullptr}};

bool get_one_option(int optid, const struct my_option *, char *) {
  if (optid == OPT_TLS_CIPHERSUITES) opt_tls_ciphersuites_set = true;
  return false;
}

std::string to_upper(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return std::toupper(c); });
  return value;
}

std::string str_or_empty(const char *value) {
  return value == nullptr ? std::string() : std::string(value);
}

bool is_uuid(const std::string &value) {
  if (value.size() != 36) return false;
  for (size_t i = 0; i < value.size(); i++) {
    const bool dash_position = (i == 8 || i == 13 || i == 18 || i == 23);
    if (dash_position) {
      if (value[i] != '-') return false;
    } else if (!std::isxdigit(static_cast<unsigned char>(value[i]))) {
      return false;
    }
  }
  return true;
}

bool is_host_port(const std::string &value) {
  const size_t colon = value.rfind(':');
  if (colon == std::string::npos || colon == 0 || colon + 1 >= value.size())
    return false;
  const std::string port = value.substr(colon + 1);
  if (!std::all_of(port.begin(), port.end(),
                   [](unsigned char c) { return std::isdigit(c); }))
    return false;
  if (port.size() > 5) return false;
  const unsigned long number = std::stoul(port);
  return number > 0 && number <= 65535;
}

/**
  Put every option variable back to its default, so a parse never sees the
  values (or dangling pointers) of a previous parse.
*/
void reset_option_variables() {
  for (const my_option *option = arbitrator_options; option->name != nullptr;
       option++) {
    if (option->value == nullptr) continue;
    switch (option->var_type & GET_TYPE_MASK) {
      case GET_STR:
        *static_cast<char **>(option->value) =
            reinterpret_cast<char *>(option->def_value);
        break;
      case GET_ULL:
        *static_cast<ulonglong *>(option->value) =
            static_cast<ulonglong>(option->def_value);
        break;
      case GET_BOOL:
        *static_cast<bool *>(option->value) = option->def_value != 0;
        break;
      default:
        break;
    }
  }
  opt_tls_ciphersuites_set = false;
}

}  // namespace

bool parse_options(int argc, char **argv, Arbitrator_options *options,
                   std::string *error) {
  reset_option_variables();

  // handle_options() modifies argc/argv; work on a copy of the vector.
  std::vector<char *> args(argv, argv + argc);
  args.push_back(nullptr);
  int args_count = argc;
  char **args_ptr = args.data();

  if (handle_options(&args_count, &args_ptr, arbitrator_options,
                     get_one_option)) {
    *error = "Invalid command line or option file options.";
    return true;
  }
  // handle_options() leaves only the arguments that are not options.
  if (args_count > 0) {
    *error = std::string("Unexpected argument: ") + args_ptr[0];
    return true;
  }

  Arbitrator_options parsed;
  parsed.group_name = str_or_empty(opt_group_name);
  parsed.local_address = str_or_empty(opt_local_address);
  parsed.group_seeds = str_or_empty(opt_group_seeds);
  parsed.ip_allowlist = str_or_empty(opt_ip_allowlist);
  parsed.ssl_mode = to_upper(str_or_empty(opt_ssl_mode));
  parsed.ssl_ca = str_or_empty(opt_ssl_ca);
  parsed.ssl_capath = str_or_empty(opt_ssl_capath);
  parsed.ssl_cert = str_or_empty(opt_ssl_cert);
  parsed.ssl_key = str_or_empty(opt_ssl_key);
  parsed.ssl_cipher = str_or_empty(opt_ssl_cipher);
  parsed.ssl_crl = str_or_empty(opt_ssl_crl);
  parsed.ssl_crlpath = str_or_empty(opt_ssl_crlpath);
  parsed.tls_version = str_or_empty(opt_tls_version);
  parsed.tls_ciphersuites = str_or_empty(opt_tls_ciphersuites);
  parsed.tls_ciphersuites_set = opt_tls_ciphersuites_set;
  parsed.ssl_fips_mode = to_upper(str_or_empty(opt_ssl_fips_mode));
  parsed.member_expel_timeout = opt_member_expel_timeout;
  parsed.message_cache_size = opt_message_cache_size;
  parsed.join_timeout = opt_join_timeout;
  parsed.unreachable_majority_timeout = opt_unreachable_majority_timeout;
  parsed.rejoin_tries = opt_rejoin_tries;
  parsed.rejoin_interval = opt_rejoin_interval;
  parsed.unsupported_member_grace = opt_unsupported_member_grace;
  parsed.compression_threshold = opt_compression_threshold;
  parsed.communication_max_message_size = opt_max_message_size;
  parsed.log_file = str_or_empty(opt_log_file);
  parsed.pid_file = str_or_empty(opt_pid_file);
  parsed.server_uuid = str_or_empty(opt_server_uuid);
  parsed.debug_path = str_or_empty(opt_debug_path);
  parsed.daemon = opt_daemon;
  parsed.debug = opt_debug;
  parsed.verbose = opt_verbose;
  parsed.help = opt_help;
  parsed.version = opt_version;
  *options = parsed;

  if (options->help || options->version) return false;
  return validate_options(*options, error);
}

bool validate_options(const Arbitrator_options &options, std::string *error) {
  if (options.group_name.empty()) {
    *error = "--group-name is required.";
    return true;
  }
  if (!is_uuid(options.group_name)) {
    *error = "--group-name must be a UUID: '" + options.group_name + "'.";
    return true;
  }
  if (options.local_address.empty()) {
    *error = "--local-address is required.";
    return true;
  }
  if (!is_host_port(options.local_address)) {
    *error =
        "--local-address must be host:port: '" + options.local_address + "'.";
    return true;
  }
  if (options.group_seeds.empty()) {
    *error = "--group-seeds is required.";
    return true;
  }
  if (!options.server_uuid.empty() && !is_uuid(options.server_uuid)) {
    *error = "--server-uuid must be a UUID: '" + options.server_uuid + "'.";
    return true;
  }
  if (options.server_uuid == options.group_name &&
      !options.server_uuid.empty()) {
    *error = "--server-uuid must differ from --group-name.";
    return true;
  }
  static const char *ssl_modes[] = {"DISABLED", "REQUIRED", "VERIFY_CA",
                                    "VERIFY_IDENTITY"};
  if (std::find(std::begin(ssl_modes), std::end(ssl_modes), options.ssl_mode) ==
      std::end(ssl_modes)) {
    *error =
        "--ssl-mode must be DISABLED, REQUIRED, VERIFY_CA or "
        "VERIFY_IDENTITY: '" +
        options.ssl_mode + "'.";
    return true;
  }
  static const char *fips_modes[] = {"OFF", "ON", "STRICT"};
  if (std::find(std::begin(fips_modes), std::end(fips_modes),
                options.ssl_fips_mode) == std::end(fips_modes)) {
    *error = "--ssl-fips-mode must be OFF, ON or STRICT: '" +
             options.ssl_fips_mode + "'.";
    return true;
  }
  if (options.message_cache_size < MIN_MESSAGE_CACHE_SIZE) {
    *error = "--message-cache-size must be at least " +
             std::to_string(MIN_MESSAGE_CACHE_SIZE) + ".";
    return true;
  }
  if (options.join_timeout == 0) {
    *error = "--join-timeout must be greater than 0.";
    return true;
  }
  return false;
}

void build_gcs_parameters(const Arbitrator_options &options,
                          Gcs_interface_parameters &params) {
  params.add_parameter("group_name", options.group_name);
  params.add_parameter("local_node", options.local_address);
  params.add_parameter("peer_nodes", options.group_seeds);
  // An arbitrator never seeds a group: it holds no data.
  params.add_parameter("bootstrap_group", "false");
  params.add_parameter("poll_spin_loops", "0");
  params.add_parameter("member_expel_timeout",
                       std::to_string(options.member_expel_timeout));
  params.add_parameter("xcom_cache_size",
                       std::to_string(options.message_cache_size));
  params.add_parameter("communication_stack", std::to_string(XCOM_PROTOCOL));
  params.add_parameter("join_attempts", "10");
  params.add_parameter("join_sleep_time", "5");

  if (options.compression_threshold > 0) {
    params.add_parameter("compression", "on");
    params.add_parameter("compression_threshold",
                         std::to_string(options.compression_threshold));
  } else {
    params.add_parameter("compression", "off");
  }

  if (options.communication_max_message_size > 0) {
    params.add_parameter("fragmentation", "on");
    params.add_parameter(
        "fragmentation_threshold",
        std::to_string(options.communication_max_message_size));
  } else {
    params.add_parameter("fragmentation", "off");
  }

  params.add_parameter("ssl_mode", options.ssl_mode);
  if (options.ssl_mode != "DISABLED") {
    /*
      Pass only what was given. GCS turns a missing parameter into "use the
      default", but takes an empty one as given: an empty ca_file makes it
      refuse the default CA locations.
    */
    auto add_if_set = [&params](const char *name, const std::string &value) {
      if (!value.empty()) params.add_parameter(name, value);
    };
    add_if_set("server_key_file", options.ssl_key);
    add_if_set("server_cert_file", options.ssl_cert);
    add_if_set("client_key_file", options.ssl_key);
    add_if_set("client_cert_file", options.ssl_cert);
    add_if_set("ca_file", options.ssl_ca);
    add_if_set("ca_path", options.ssl_capath);
    add_if_set("cipher", options.ssl_cipher);
    add_if_set("tls_version", options.tls_version);
    // GCS reads these two without a default when TLS is on.
    params.add_parameter("xcom_ssl_socket_timeout", "");
    params.add_parameter("xcom_ssl_accept_retries", "");
    if (options.tls_ciphersuites_set)
      params.add_parameter("tls_ciphersuites", options.tls_ciphersuites);
    if (!options.ssl_crl.empty())
      params.add_parameter("crl_file", options.ssl_crl);
    if (!options.ssl_crlpath.empty())
      params.add_parameter("crl_path", options.ssl_crlpath);
    params.add_parameter("ssl_fips_mode", options.ssl_fips_mode);
  }

  std::string allowlist = options.ip_allowlist;
  allowlist.erase(std::remove(allowlist.begin(), allowlist.end(), ' '),
                  allowlist.end());
  std::transform(allowlist.begin(), allowlist.end(), allowlist.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  // As in the plugin: AUTOMATIC lets GCS build the list itself.
  if (allowlist.find("automatic") == std::string::npos)
    params.add_parameter("ip_allowlist", options.ip_allowlist);

  // The debug trace file is only created on request (--debug).
  if (options.debug) {
    params.add_parameter("communication_debug_file", "GCS_DEBUG_TRACE");
    params.add_parameter("communication_debug_path", options.debug_path);
  }
}

void print_usage() {
  printf("mysql-gr-arbitrator  Ver %s for %s on %s (%s)\n",
         MYSQL_SERVER_VERSION, SYSTEM_TYPE, MACHINE_TYPE,
         MYSQL_COMPILATION_COMMENT);
  printf(
      "\nGroup Replication arbitrator: a lightweight voting member that "
      "holds no data.\nIt joins a group through the XCom communication "
      "stack, counts toward the\nmajority and discards all replicated "
      "transactions.\n\n");
  printf("Usage: mysql-gr-arbitrator [OPTIONS]\n\n");
  printf(
      "Options are also read from the [mysql-gr-arbitrator] group of option "
      "files.\n");
  my_print_help(arbitrator_options);
  my_print_variables(arbitrator_options);
}

}  // namespace gr_arbitrator
