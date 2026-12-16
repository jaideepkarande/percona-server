# ==== Purpose ====
#
# Skip the test unless the mysql-gr-arbitrator daemon was built.
#
# ==== Usage ====
#
# --source ../include/have_gr_arbitrator.inc

if (!$MYSQL_GR_ARBITRATOR)
{
  --skip Test requires the mysql-gr-arbitrator binary
}
--source include/have_group_replication_xcom_communication_stack.inc
