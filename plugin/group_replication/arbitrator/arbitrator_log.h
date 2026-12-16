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

#ifndef GR_ARBITRATOR_LOG_INCLUDED
#define GR_ARBITRATOR_LOG_INCLUDED

#include <cstdio>
#include <mutex>
#include <string>

#include "plugin/group_replication/libmysqlgcs/include/mysql/gcs/gcs_logging.h"

namespace gr_arbitrator {

enum class Log_level { ERROR, WARNING, INFO, DEBUG };

/**
  Process-wide log of the arbitrator.

  Writes one timestamped line per event to a file (or stderr). It is also
  installed as the GCS logger, so messages from the group communication
  library land in the same file.
*/
class Log final : public Logger_interface {
 public:
  static Log &instance();

  /**
    Open the log file. An empty path logs to stderr.
    @return true on error
  */
  bool open(const std::string &path);

  /** Reopen the log file (SIGHUP, log rotation). */
  void reopen();

  void close();

  void set_verbose(bool verbose) { m_verbose = verbose; }

  void write(Log_level level, const std::string &message);

  // Logger_interface (GCS)
  enum_gcs_error initialize() override { return GCS_OK; }
  enum_gcs_error finalize() override { return GCS_OK; }
  void log_event(const gcs_log_level_t level,
                 const std::string &message) override;

 private:
  Log() = default;

  std::mutex m_lock;
  std::string m_path;
  FILE *m_file{nullptr};
  bool m_verbose{false};
};

void log_error(const std::string &message);
void log_warning(const std::string &message);
void log_info(const std::string &message);

}  // namespace gr_arbitrator

#endif  // GR_ARBITRATOR_LOG_INCLUDED
