# mysql-gr-arbitrator

A lightweight Group Replication arbitrator for Percona Server, in the spirit
of the Galera arbitrator (`garbd`) of Percona XtraDB Cluster.

The arbitrator is a member of the group that votes but holds no data. It is
not a `mysqld`: it has no SQL port, no storage engine and no data directory.
It joins the group through the XCom communication stack, counts toward the
majority, and discards every transaction the group replicates.

Use it to make a group of two data members (or any even number) survive the
loss of one data member, or a network split, without a third full server:

| Group               | One data member lost       | Split D1 \| {D2, arbitrator} |
|---------------------|----------------------------|------------------------------|
| D1, D2              | no majority: writes stop   | both sides block             |
| D1, D2, arbitrator  | the survivor keeps working | {D2, arbitrator} continues   |

## Requirements

- Every data member runs a Percona Server build with arbitrator support,
  from the same release line as the arbitrator. The arbitrator leaves a group
  with a member that does not support arbitrators (exit code 3).
- `group_replication_communication_stack=XCOM` (the default). The MYSQL
  stack is not supported.
- `group_replication_ip_allowlist` of the data members includes the
  arbitrator's host.
- At most one arbitrator per group.

## Running it

```
mysql-gr-arbitrator \
  --group-name=aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa \
  --local-address=arb.example.com:33061 \
  --group-seeds=db1.example.com:33061,db2.example.com:33061 \
  --log-file=/var/log/mysql-gr-arbitrator.log \
  --pid-file=/run/mysql-gr-arbitrator.pid
```

Options can also go in the `[mysql-gr-arbitrator]` group of an option file
(`--defaults-file=...`). `mysql-gr-arbitrator --help` lists them all. The
most important:

| Option | Default | Meaning |
|---|---|---|
| `--group-name` | required | `group_replication_group_name` of the group |
| `--local-address` | required | host:port the arbitrator listens on for group communication |
| `--group-seeds` | required | data members to contact (their `group_replication_local_address`) |
| `--ssl-mode`, `--ssl-ca`, `--ssl-cert`, `--ssl-key`, ... | DISABLED | must match `group_replication_ssl_mode` of the data members |
| `--member-expel-timeout` | 5 | use the data members' `group_replication_member_expel_timeout` |
| `--message-cache-size` | 128 MiB | XCom message cache (minimum 128 MiB) |
| `--join-timeout` | 60 | seconds to wait for the first view |
| `--unreachable-majority-timeout` | 60 | seconds in a minority, cut off from every data member, before leaving (0: never) |
| `--rejoin-tries`, `--rejoin-interval` | 3, 60 | rejoins after being expelled: the first at once, then every interval |
| `--server-uuid` | random | the member UUID shown in `replication_group_members` |
| `--daemon` | off | run in the background (needs `--log-file`) |

Signals: `SIGTERM`/`SIGINT` leave the group and exit 0. `SIGHUP` reopens the
log file.

On the data members the arbitrator shows in
`performance_schema.replication_group_members` with
`MEMBER_ROLE = 'ARBITRATOR'`, `MEMBER_STATE = 'ONLINE'` and its XCom port as
`MEMBER_PORT`. Do not list it as a MySQL Router destination. Replicas that
follow the group with asynchronous connection failover
(`asynchronous_connection_failover_add_managed`) skip it.

## What the data members do differently

An arbitrator never goes through recovery and is never:

- a recovery or clone donor;
- a primary (`group_replication_set_as_primary()` and
  `group_replication_switch_to_single_primary_mode()` refuse its UUID);
- counted in certification garbage collection, AFTER-consistency
  acknowledgements, or the replies a group action waits for;
- compared in a joiner's version and option checks.

A data member logs a warning when the group has more than one arbitrator.
Groups without an arbitrator behave as before.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | stopped by a signal |
| 1 | bad options |
| 2 | could not join (no view within `--join-timeout`) |
| 3 | a member without arbitrator support, or an unknown protocol version |
| 4 | no data member left, or cut off from all of them for `--unreachable-majority-timeout` |
| 5 | expelled and every rejoin attempt failed |
| 6 | the group already has an arbitrator; do not restart |

With systemd, use `Restart=on-failure` and `RestartPreventExitStatus=1 6`.

## Resources

The arbitrator receives the whole replication stream (as `garbd` does): put
it on a network that can carry it. Its memory is bounded by
`--message-cache-size` plus a small fixed overhead; it writes nothing to disk
except its log and pid file.
