# ==== Purpose ====
#
# Start mysql-gr-arbitrator in the background and wait until the group
# shows it ONLINE with role ARBITRATOR.
#
# ==== Usage ====
#
# --let $gr_arbitrator_port= PORT             # XCom port of the arbitrator
# --let $gr_arbitrator_seeds= HOST:PORT,...   # seeds (data members)
# [--let $gr_arbitrator_uuid= UUID]           # default: the lowest UUID
# [--let $gr_arbitrator_extra_options= ...]
# [--let $gr_arbitrator_skip_wait= 1]         # do not wait for ONLINE
# --source ../include/gr_arbitrator_start.inc
#
# Uses $group_replication_group_name and the current connection to wait.
# The pid is in $MYSQLTEST_VARDIR/tmp/gr_arbitrator.pid, the log in
# $MYSQLTEST_VARDIR/log/gr_arbitrator.log. When the arbitrator exits, its
# exit code is written to $MYSQLTEST_VARDIR/tmp/gr_arbitrator.exit (see
# gr_arbitrator_wait_exit.inc).

--let $include_filename= gr_arbitrator_start.inc
--source include/begin_include_file.inc

if (!$gr_arbitrator_port)
{
  --die ERROR IN TEST: set $gr_arbitrator_port
}
if (!$gr_arbitrator_seeds)
{
  --die ERROR IN TEST: set $gr_arbitrator_seeds
}

--let $_gr_arbitrator_uuid= $gr_arbitrator_uuid
if ($_gr_arbitrator_uuid == '')
{
  # Lowest UUID, so the tests do not depend on random UUID order.
  --let $_gr_arbitrator_uuid= 00000000-0000-0000-0000-000000000001
}

--let $gr_arbitrator_pid_file= $MYSQLTEST_VARDIR/tmp/gr_arbitrator.pid
--let $gr_arbitrator_log_file= $MYSQLTEST_VARDIR/log/gr_arbitrator.log

# An arbitrator left behind by an aborted test would join this test's
# group: kill it.
--let _GR_ARBITRATOR_PID_FILE= $gr_arbitrator_pid_file
--perl
  use strict;
  my $file = $ENV{'_GR_ARBITRATOR_PID_FILE'};
  if (open(my $fh, '<', $file)) {
    my $pid = <$fh>;
    close($fh);
    chomp($pid);
    if ($pid =~ /^\d+$/ && kill(0, $pid)) {
      kill('KILL', $pid);
      my $tries = 100;
      while (kill(0, $pid) && $tries-- > 0) {
        select(undef, undef, undef, 0.1);
      }
    }
  }
EOF
--remove_files_wildcard $MYSQLTEST_VARDIR/tmp gr_arbitrator.pid
--remove_files_wildcard $MYSQLTEST_VARDIR/tmp gr_arbitrator.exit

# Start it from perl: stdout and stderr both go to the .out file, so the
# daemon holds no pipe of mysqltest open (mysqltest would wait for EOF).
# A detached watcher runs it and writes its exit code to the .exit file.
--let _GR_ARBITRATOR_CMD= $MYSQL_GR_ARBITRATOR --no-defaults --group-name=$group_replication_group_name --local-address=127.0.0.1:$gr_arbitrator_port --group-seeds=$gr_arbitrator_seeds --server-uuid=$_gr_arbitrator_uuid --log-file=$gr_arbitrator_log_file --pid-file=$gr_arbitrator_pid_file --join-timeout=60 $gr_arbitrator_extra_options
--let _GR_ARBITRATOR_OUT= $MYSQLTEST_VARDIR/log/gr_arbitrator.out
--let _GR_ARBITRATOR_EXIT_FILE= $MYSQLTEST_VARDIR/tmp/gr_arbitrator.exit
--perl
  use strict;
  use POSIX qw(setsid);
  my $pid = fork();
  die "fork failed: $!" unless defined $pid;
  if ($pid == 0) {
    setsid();
    open(STDIN, '<', '/dev/null');
    open(STDOUT, '>>', $ENV{'_GR_ARBITRATOR_OUT'});
    open(STDERR, '>&', \*STDOUT);
    my @cmd = split(' ', $ENV{'_GR_ARBITRATOR_CMD'});
    system { $cmd[0] } @cmd;
    my $status = $?;
    my $code = ($status == -1) ? 'exec failed'
             : ($status & 127) ? 'signal ' . ($status & 127)
             : ($status >> 8);
    my $tmp = $ENV{'_GR_ARBITRATOR_EXIT_FILE'} . '.tmp';
    if (open(my $fh, '>', $tmp)) {
      print $fh "$code\n";
      close($fh);
      rename($tmp, $ENV{'_GR_ARBITRATOR_EXIT_FILE'});
    }
    POSIX::_exit(0);
  }
EOF

# Wait for the daemon to write its pid file (or to exit).
--let _GR_ARBITRATOR_PID_FILE= $gr_arbitrator_pid_file
--let _GR_ARBITRATOR_OUT= $MYSQLTEST_VARDIR/log/gr_arbitrator.out
--perl
  use strict;
  my $file = $ENV{'_GR_ARBITRATOR_PID_FILE'};
  my $exit_file = $ENV{'_GR_ARBITRATOR_EXIT_FILE'};
  my $tries = 300;
  while (!-s $file && !-e $exit_file && $tries-- > 0) {
    select(undef, undef, undef, 0.1);
  }
  if (!-s $file && !-e $exit_file) {
    if (open(my $fh, '<', $ENV{'_GR_ARBITRATOR_OUT'})) {
      print while <$fh>;
    }
    die "mysql-gr-arbitrator did not start";
  }
EOF

if (!$gr_arbitrator_skip_wait)
{
  --let $wait_condition= SELECT COUNT(*) = 1 FROM performance_schema.replication_group_members WHERE MEMBER_ID = '$_gr_arbitrator_uuid' AND MEMBER_STATE = 'ONLINE' AND MEMBER_ROLE = 'ARBITRATOR'
  --let $wait_timeout= 90
  --source include/wait_condition_or_abort.inc
}

--let $include_filename= gr_arbitrator_start.inc
--source include/end_include_file.inc
