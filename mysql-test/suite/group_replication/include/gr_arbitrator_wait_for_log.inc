# ==== Purpose ====
#
# Wait until a file contains at least $assert_count lines matching
# $assert_select, then run assert_grep.inc with the same arguments.
#
# ==== Usage ====
#
# --let $assert_text= TEXT
# --let $assert_file= FILE
# --let $assert_select= REGEX
# --let $assert_count= N
# [--let $wait_timeout= SECONDS]   # default 60
# --source ../include/gr_arbitrator_wait_for_log.inc

--let _GR_WAIT_FILE= $assert_file
--let _GR_WAIT_SELECT= $assert_select
--let _GR_WAIT_COUNT= $assert_count
--let _GR_WAIT_TIMEOUT= $wait_timeout
--perl
  use strict;
  my $tries = ($ENV{'_GR_WAIT_TIMEOUT'} || 60) * 10;
  my $count = 0;
  while ($tries-- > 0) {
    $count = 0;
    if (open(my $fh, '<', $ENV{'_GR_WAIT_FILE'})) {
      while (<$fh>) { $count++ if /$ENV{'_GR_WAIT_SELECT'}/; }
      close($fh);
    }
    last if $count >= $ENV{'_GR_WAIT_COUNT'};
    select(undef, undef, undef, 0.1);
  }
EOF
--let $wait_timeout=
--source include/assert_grep.inc
