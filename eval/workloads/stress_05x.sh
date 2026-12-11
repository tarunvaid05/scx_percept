#!/usr/bin/env bash
# Load level for the load sweep: one CPU worker per two CPUs (half loaded). Same metric as stress.sh.
exec env STRESS_WORKERS="$(( $(nproc) / 2 ))" bash "$(dirname "$0")/stress.sh"
