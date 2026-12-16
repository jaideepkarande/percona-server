# Copyright (c) 2026 Percona LLC and/or its affiliates. All rights reserved.
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; version 2 of the License.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301  USA

# mysql-gr-arbitrator: a standalone Group Replication arbitrator.
# It links the group communication library and mysys only, no server code.

IF(WIN32)
  # The arbitrator is supported on Unix-like systems only.
  RETURN()
ENDIF()

INCLUDE_DIRECTORIES(
  SYSTEM
  ${CMAKE_SOURCE_DIR}/plugin/group_replication/libmysqlgcs/include
  ${CMAKE_BINARY_DIR}/plugin/group_replication/libmysqlgcs/include
  ${CMAKE_BINARY_DIR}/plugin/group_replication/libmysqlgcs
  ${CMAKE_BINARY_DIR}/plugin/group_replication/libmysqlgcs/xdr_gen
  ${CMAKE_SOURCE_DIR}/plugin/group_replication/libmysqlgcs/src/interface
  ${CMAKE_SOURCE_DIR}/plugin/group_replication/libmysqlgcs/src/bindings/xcom
  ${CMAKE_SOURCE_DIR}/plugin/group_replication/libmysqlgcs/src/bindings/xcom/xcom)

# Arbitrator logic without GCS wiring: options, member-info codec, view
# rules. Shared with the unit tests, which bring their own copy of the plugin
# message framing (gr_unit_test_resource).
ADD_LIBRARY(gr_arbitrator_core STATIC
  arbitrator_log.cc
  arbitrator_member_info.cc
  arbitrator_options.cc
  arbitrator_view.cc
  )
ADD_DEPENDENCIES(gr_arbitrator_core GenError)
TARGET_LINK_LIBRARIES(gr_arbitrator_core PUBLIC mysqlgcs mysys strings)

# The GCS runtime, plus the plugin message framing reused as is (it has no
# server dependency).
ADD_LIBRARY(gr_arbitrator_lib STATIC
  arbitrator.cc
  ../src/gcs_plugin_messages.cc
  ../src/plugin_messages/group_action_message.cc
  )
ADD_DEPENDENCIES(gr_arbitrator_lib GenError)
TARGET_LINK_LIBRARIES(gr_arbitrator_lib
  PUBLIC gr_arbitrator_core mysqlgcs mysys strings ext::lz4 ext::xxhash)

MYSQL_ADD_EXECUTABLE(mysql-gr-arbitrator
  main.cc
  COMPONENT Server
  LINK_LIBRARIES gr_arbitrator_lib
  )
