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

/**
  @file
  mysql-gr-arbitrator: a lightweight Group Replication arbitrator.

  Like the Galera arbitrator (garbd) for Percona XtraDB Cluster, it is a
  voting member that holds no data. Two data members and one arbitrator form
  a group that survives the loss of either data member: the survivor and the
  arbitrator still have the majority, and a network split leaves at most one
  side able to make progress.
*/

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include "my_alloc.h"
#include "my_default.h"
#include "my_sys.h"
#include "mysql_version.h"
#include "plugin/group_replication/arbitrator/arbitrator.h"
#include "plugin/group_replication/arbitrator/arbitrator_log.h"
#include "plugin/group_replication/arbitrator/arbitrator_options.h"

using namespace gr_arbitrator;

namespace {

/** Detach from the terminal. @return true on error */
bool daemonize() {
  const pid_t pid = fork();
  if (pid < 0) return true;
  if (pid > 0) _exit(EXIT_OK);  // parent
  if (setsid() < 0) return true;
  const int null_fd = open("/dev/null", O_RDWR);
  if (null_fd >= 0) {
    dup2(null_fd, STDIN_FILENO);
    dup2(null_fd, STDOUT_FILENO);
    dup2(null_fd, STDERR_FILENO);
    if (null_fd > STDERR_FILENO) close(null_fd);
  }
  return false;
}

bool write_pid_file(const std::string &path) {
  FILE *file = fopen(path.c_str(), "w");
  if (file == nullptr) return true;
  fprintf(file, "%d\n", static_cast<int>(getpid()));
  return fclose(file) != 0;
}

/**
  Signals are blocked in every thread (GCS threads inherit the mask) and
  handled here, synchronously, so the handling may take locks.
*/
/** Set by main() before it sends SIGUSR2 to end signal_loop(). */
std::atomic<bool> signal_loop_done{false};

void signal_loop(Arbitrator *arbitrator, sigset_t signals) {
  while (true) {
    int signal_number = 0;
    if (sigwait(&signals, &signal_number) != 0) continue;
    if (signal_number == SIGUSR2) {
      // Only main() ends this thread; a SIGUSR2 from outside is ignored, or
      // later SIGTERMs would stay blocked forever.
      if (signal_loop_done.load()) return;
      continue;
    }
    if (signal_number == SIGHUP) {
      arbitrator->request_log_reopen();
      continue;
    }
    log_info(std::string("Received signal ") + strsignal(signal_number) +
             "; leaving the group.");
    arbitrator->request_stop();
    // Keep waiting: further signals must not stay pending and blocked.
  }
}

}  // namespace

int main(int argc, char **argv) {
  MY_INIT(argv[0]);

  MEM_ROOT alloc{PSI_NOT_INSTRUMENTED, 512};
  if (load_defaults("my", load_default_groups, &argc, &argv, &alloc)) {
    fprintf(stderr, "mysql-gr-arbitrator: could not read option files.\n");
    my_end(0);
    return EXIT_BAD_OPTIONS;
  }

  Arbitrator_options options;
  std::string error;
  if (parse_options(argc, argv, &options, &error)) {
    fprintf(stderr, "mysql-gr-arbitrator: %s Use --help for usage.\n",
            error.c_str());
    my_end(0);
    return EXIT_BAD_OPTIONS;
  }
  if (options.help) {
    print_usage();
    my_end(0);
    return EXIT_OK;
  }
  if (options.version) {
    printf("mysql-gr-arbitrator  Ver %s for %s on %s (%s)\n",
           MYSQL_SERVER_VERSION, SYSTEM_TYPE, MACHINE_TYPE,
           MYSQL_COMPILATION_COMMENT);
    my_end(0);
    return EXIT_OK;
  }
  if (options.daemon && options.log_file.empty()) {
    fprintf(stderr, "mysql-gr-arbitrator: --daemon requires --log-file.\n");
    my_end(0);
    return EXIT_BAD_OPTIONS;
  }

  // Fork before any thread exists: XCom starts threads at initialization.
  if (options.daemon && daemonize()) {
    fprintf(stderr, "mysql-gr-arbitrator: could not daemonize: %s\n",
            strerror(errno));
    my_end(0);
    return EXIT_BAD_OPTIONS;
  }

  if (Log::instance().open(options.log_file)) {
    fprintf(stderr, "mysql-gr-arbitrator: could not open log file '%s': %s\n",
            options.log_file.c_str(), strerror(errno));
    my_end(0);
    return EXIT_BAD_OPTIONS;
  }
  Log::instance().set_verbose(options.verbose);

  if (!options.pid_file.empty() && write_pid_file(options.pid_file)) {
    log_error("Could not write the pid file '" + options.pid_file + "'.");
    my_end(0);
    return EXIT_BAD_OPTIONS;
  }

  sigset_t signals;
  sigemptyset(&signals);
  sigaddset(&signals, SIGTERM);
  sigaddset(&signals, SIGINT);
  sigaddset(&signals, SIGHUP);
  sigaddset(&signals, SIGUSR2);
  pthread_sigmask(SIG_BLOCK, &signals, nullptr);
  // A peer closing a TLS connection must not kill the process.
  signal(SIGPIPE, SIG_IGN);

  log_info(std::string("mysql-gr-arbitrator ") + MYSQL_SERVER_VERSION +
           " starting.");

  Exit_code code = EXIT_OK;
  {
    Arbitrator arbitrator(options);
    std::thread signal_thread(signal_loop, &arbitrator, signals);
    code = arbitrator.run();
    // The signal thread may still wait; end it before the arbitrator goes.
    signal_loop_done.store(true);
    pthread_kill(signal_thread.native_handle(), SIGUSR2);
    signal_thread.join();
  }

  log_info("mysql-gr-arbitrator exiting with code " + std::to_string(code) +
           ".");
  if (!options.pid_file.empty()) unlink(options.pid_file.c_str());
  Log::instance().close();
  my_end(0);
  return code;
}
