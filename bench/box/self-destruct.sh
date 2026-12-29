#!/usr/bin/env bash
# On-box TTL safety net for jam bench boxes, run every few minutes by
# jam-bench-self-destruct.timer. Deletes THIS server via the Hetzner API once
# the deadline written at create time passes, so a crashed or abandoned
# session cannot leak an hourly-billed box. Deployed by bench/box/benchbox
# via cloud-init; not meant to run anywhere but a bench box.
set -u

deadline_file=/var/lib/jam-bench/deadline
token_file=/root/.hcloud-token
now=$(date +%s)

if [ -f "$deadline_file" ]; then
  deadline=$(cat "$deadline_file" 2>/dev/null || echo 0)
  case "$deadline" in
    '' | *[!0-9]*) deadline=0 ;;
  esac
  if [ "$now" -lt "$deadline" ]; then
    exit 0
  fi
  reason="TTL deadline passed"
else
  # No deadline means create-time arming failed or the box was created outside
  # benchbox. Backstop: no bench session legitimately runs a box this long.
  uptime_s=$(awk '{ print int($1) }' /proc/uptime)
  if [ "$uptime_s" -lt 86400 ]; then
    exit 0
  fi
  reason="no TTL deadline and uptime exceeded 24h"
fi

if [ ! -s "$token_file" ]; then
  logger -t jam-bench-self-destruct "cannot self-destruct ($reason): missing $token_file"
  exit 0
fi

instance_id=$(curl -fsS --max-time 10 http://169.254.169.254/hetzner/v1/metadata/instance-id) || {
  logger -t jam-bench-self-destruct "cannot self-destruct ($reason): metadata service unreachable"
  exit 0
}

logger -t jam-bench-self-destruct "$reason; deleting server $instance_id"
# The auth header goes through a curl config on stdin, never argv: process
# command lines are world-readable via /proc, and the unprivileged bench
# workload must not be able to recover the token when the timer fires.
if ! curl -fsS --max-time 30 -X DELETE -K - \
  "https://api.hetzner.cloud/v1/servers/$instance_id" >/dev/null <<EOF
header = "Authorization: Bearer $(cat "$token_file")"
EOF
then
  logger -t jam-bench-self-destruct "delete API call failed; will retry on the next timer tick"
fi
