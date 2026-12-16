# ==== Purpose ====
#
# A single-primary group of server1 (primary, bootstraps) and server2 plus
# the arbitrator on $SERVER_GR_PORT_3. Like every include it returns on the
# caller's connection.
#
# ==== Usage ====
#
# --let $rpl_skip_group_replication_start= 1
# --let $rpl_server_count= 2
# --source include/group_replication.inc
# [--let $gr_arbitrator_extra_options= ...]
# --source ../include/gr_arbitrator_setup.inc
#
# Sets $server1_uuid, $server2_uuid and $arbitrator_uuid.

--let $include_filename= gr_arbitrator_setup.inc
--source include/begin_include_file.inc

--let $arbitrator_uuid= 00000000-0000-0000-0000-000000000001

--let $rpl_connection_name= server1
--source include/connection.inc
--let $server1_uuid= `SELECT @@server_uuid`
--source include/start_and_bootstrap_group_replication.inc

--let $rpl_connection_name= server2
--source include/connection.inc
--let $server2_uuid= `SELECT @@server_uuid`
--source include/start_group_replication.inc

--let $rpl_connection_name= server1
--source include/connection.inc
--let $gr_arbitrator_port= $SERVER_GR_PORT_3
--let $gr_arbitrator_seeds= 127.0.0.1:$SERVER_GR_PORT_1,127.0.0.1:$SERVER_GR_PORT_2
--let $gr_arbitrator_uuid= $arbitrator_uuid
--source ../include/gr_arbitrator_start.inc

--let $group_replication_number_of_members= 3
--source include/gr_wait_for_number_of_members.inc

--let $include_filename= gr_arbitrator_setup.inc
--source include/end_include_file.inc
