# ==== Purpose ====
#
# Send a signal to the arbitrator (default) or to the process whose pid is
# in a pid file (for example a mysqld's @@GLOBAL.pid_file), without waiting.
#
# ==== Usage ====
#
# --let $gr_signal= STOP | CONT | KILL | TERM
# [--let $gr_signal_pid_file= PATH]   # default: the arbitrator's pid file
# --source ../include/gr_arbitrator_signal.inc

--let $include_filename= gr_arbitrator_signal.inc
--source include/begin_include_file.inc

if ($gr_signal == '')
{
  --die ERROR IN TEST: set $gr_signal
}
--let _GR_SIGNAL= $gr_signal
--let _GR_SIGNAL_PID_FILE= $gr_signal_pid_file
if (!$gr_signal_pid_file)
{
  --let _GR_SIGNAL_PID_FILE= $MYSQLTEST_VARDIR/tmp/gr_arbitrator.pid
}
--perl
  use strict;
  my $file = $ENV{'_GR_SIGNAL_PID_FILE'};
  open(my $fh, '<', $file) or die "cannot read $file: $!";
  my $pid = <$fh>;
  close($fh);
  chomp($pid);
  $pid =~ /^\d+$/ or die "bad pid '$pid' in $file";
  kill($ENV{'_GR_SIGNAL'}, $pid) or die "kill -$ENV{'_GR_SIGNAL'} $pid: $!";
EOF
--let $gr_signal=
--let $gr_signal_pid_file=

--let $include_filename= gr_arbitrator_signal.inc
--source include/end_include_file.inc
