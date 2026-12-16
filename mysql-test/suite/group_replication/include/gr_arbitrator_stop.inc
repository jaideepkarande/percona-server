# ==== Purpose ====
#
# Stop mysql-gr-arbitrator started by gr_arbitrator_start.inc: send a
# signal (SIGTERM by default: the arbitrator leaves the group, then exits)
# and wait until the process is gone.
#
# ==== Usage ====
#
# [--let $gr_arbitrator_signal= KILL]   # default TERM
# --source ../include/gr_arbitrator_stop.inc

--let $include_filename= gr_arbitrator_stop.inc
--source include/begin_include_file.inc

--let _GR_ARBITRATOR_PID_FILE= $MYSQLTEST_VARDIR/tmp/gr_arbitrator.pid
--let _GR_ARBITRATOR_SIGNAL= $gr_arbitrator_signal
--let _GR_ARBITRATOR_EXIT_FILE= $MYSQLTEST_VARDIR/tmp/gr_arbitrator.exit
--perl
  use strict;
  my $file = $ENV{'_GR_ARBITRATOR_PID_FILE'};
  my $signal = $ENV{'_GR_ARBITRATOR_SIGNAL'} || 'TERM';
  # Already gone: nothing to stop.
  exit(0) if (!-e $file && -e $ENV{'_GR_ARBITRATOR_EXIT_FILE'});
  open(my $fh, '<', $file) or die "cannot read $file: $!";
  my $pid = <$fh>;
  close($fh);
  chomp($pid);
  $pid =~ /^\d+$/ or die "bad pid '$pid' in $file";
  kill($signal, $pid);
  my $tries = 600;
  while (kill(0, $pid) && $tries-- > 0) {
    select(undef, undef, undef, 0.1);
  }
  die "mysql-gr-arbitrator ($pid) did not stop" if kill(0, $pid);
  # The watcher writes the exit code right after the process ends.
  $tries = 100;
  while (!-e $ENV{'_GR_ARBITRATOR_EXIT_FILE'} && $tries-- > 0) {
    select(undef, undef, undef, 0.1);
  }
EOF
--let $gr_arbitrator_signal=
--remove_files_wildcard $MYSQLTEST_VARDIR/tmp gr_arbitrator.pid
--remove_files_wildcard $MYSQLTEST_VARDIR/tmp gr_arbitrator.exit

--let $include_filename= gr_arbitrator_stop.inc
--source include/end_include_file.inc
