#!/usr/bin/env bash
# Load level for the load sweep: one CPU worker per CPU (just saturated). Same metric as stress.sh.
exec env STRESS_WORKERS="$(nproc)" bash "$(dirname "$0")/stress.sh"
