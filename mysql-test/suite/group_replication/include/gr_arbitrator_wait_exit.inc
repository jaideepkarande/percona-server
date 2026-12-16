# ==== Purpose ====
#
# Wait until the arbitrator started by gr_arbitrator_start.inc has exited
# and check its exit code.
#
# ==== Usage ====
#
# --let $gr_arbitrator_expected_exit= CODE   # e.g. 4
# [--let $gr_arbitrator_exit_timeout= SECONDS] # default 120
# --source ../include/gr_arbitrator_wait_exit.inc
#
# On a mismatch or a timeout the arbitrator's log is printed and the test
# fails.

--let $include_filename= gr_arbitrator_wait_exit.inc
--source include/begin_include_file.inc

if ($gr_arbitrator_expected_exit == '')
{
  --die ERROR IN TEST: set $gr_arbitrator_expected_exit
}

--let _GR_ARBITRATOR_EXIT_FILE= $MYSQLTEST_VARDIR/tmp/gr_arbitrator.exit
--let _GR_ARBITRATOR_LOG= $MYSQLTEST_VARDIR/log/gr_arbitrator.log
--let _GR_ARBITRATOR_EXPECTED_EXIT= $gr_arbitrator_expected_exit
--let _GR_ARBITRATOR_EXIT_TIMEOUT= $gr_arbitrator_exit_timeout
--perl
  use strict;
  my $file = $ENV{'_GR_ARBITRATOR_EXIT_FILE'};
  my $timeout = $ENV{'_GR_ARBITRATOR_EXIT_TIMEOUT'} || 120;
  my $tries = $timeout * 10;
  while (!-e $file && $tries-- > 0) {
    select(undef, undef, undef, 0.1);
  }
  my $code = 'still running';
  if (open(my $fh, '<', $file)) {
    $code = <$fh>;
    close($fh);
    chomp($code);
  }
  if ($code ne $ENV{'_GR_ARBITRATOR_EXPECTED_EXIT'}) {
    if (open(my $log, '<', $ENV{'_GR_ARBITRATOR_LOG'})) {
      print while <$log>;
    }
    die "mysql-gr-arbitrator: expected exit code " .
        "$ENV{'_GR_ARBITRATOR_EXPECTED_EXIT'}, got '$code'";
  }
EOF
--echo # mysql-gr-arbitrator exited with code $gr_arbitrator_expected_exit
--let $gr_arbitrator_expected_exit=
--let $gr_arbitrator_exit_timeout=
--remove_files_wildcard $MYSQLTEST_VARDIR/tmp gr_arbitrator.pid
--remove_files_wildcard $MYSQLTEST_VARDIR/tmp gr_arbitrator.exit

--let $include_filename= gr_arbitrator_wait_exit.inc
--source include/end_include_file.inc
