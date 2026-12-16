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

#include "plugin/group_replication/arbitrator/arbitrator_log.h"

#include <sys/time.h>
#include <unistd.h>
#include <ctime>

namespace gr_arbitrator {

Log &Log::instance() {
  static Log log;
  return log;
}

bool Log::open(const std::string &path) {
  std::lock_guard<std::mutex> guard(m_lock);
  m_path = path;
  if (m_path.empty()) {
    m_file = stderr;
    return false;
  }
  m_file = fopen(m_path.c_str(), "a");
  if (m_file == nullptr) {
    m_file = stderr;
    return true;
  }
  return false;
}

void Log::reopen() {
  std::lock_guard<std::mutex> guard(m_lock);
  if (m_path.empty()) return;
  FILE *new_file = fopen(m_path.c_str(), "a");
  if (new_file == nullptr) return;
  if (m_file != nullptr && m_file != stderr) fclose(m_file);
  m_file = new_file;
}

void Log::close() {
  std::lock_guard<std::mutex> guard(m_lock);
  if (m_file != nullptr && m_file != stderr) fclose(m_file);
  m_file = nullptr;
}

static const char *level_name(Log_level level) {
  switch (level) {
    case Log_level::ERROR:
      return "ERROR";
    case Log_level::WARNING:
      return "Warning";
    case Log_level::INFO:
      return "Note";
    case Log_level::DEBUG:
      return "Debug";
  }
  return "Note";
}

void Log::write(Log_level level, const std::string &message) {
  if (level == Log_level::DEBUG && !m_verbose) return;

  struct timeval tv;
  gettimeofday(&tv, nullptr);
  struct tm tm_utc;
  gmtime_r(&tv.tv_sec, &tm_utc);
  char stamp[64];
  snprintf(stamp, sizeof(stamp), "%04d-%02d-%02dT%02d:%02d:%02d.%06ldZ",
           tm_utc.tm_year + 1900, tm_utc.tm_mon + 1, tm_utc.tm_mday,
           tm_utc.tm_hour, tm_utc.tm_min, tm_utc.tm_sec,
           static_cast<long>(tv.tv_usec));

  std::lock_guard<std::mutex> guard(m_lock);
  FILE *out = m_file != nullptr ? m_file : stderr;
  fprintf(out, "%s %d [%s] [mysql-gr-arbitrator] %s\n", stamp,
          static_cast<int>(getpid()), level_name(level), message.c_str());
  fflush(out);
}

void Log::log_event(const gcs_log_level_t level, const std::string &message) {
  Log_level our_level = Log_level::INFO;
  switch (level) {
    case GCS_FATAL:
    case GCS_ERROR:
      our_level = Log_level::ERROR;
      break;
    case GCS_WARN:
      our_level = Log_level::WARNING;
      break;
    case GCS_INFO:
      our_level = Log_level::INFO;
      break;
    default:
      our_level = Log_level::DEBUG;
      break;
  }
  write(our_level, "[GCS] " + message);
}

void log_error(const std::string &message) {
  Log::instance().write(Log_level::ERROR, message);
}
void log_warning(const std::string &message) {
  Log::instance().write(Log_level::WARNING, message);
}
void log_info(const std::string &message) {
  Log::instance().write(Log_level::INFO, message);
}

}  // namespace gr_arbitrator
