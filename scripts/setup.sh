#!/usr/bin/env bash
# One-time setup for scx_percept. Idempotent. Needs sudo for apt.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PKGS="clang llvm libbpf-dev libelf-dev zlib1g-dev libjansson-dev pkg-config make git bpftrace stress-ng python3-matplotlib"

echo "== apt packages"
sudo apt-get install -y $PKGS

echo "== scx repo (common headers + baseline schedulers)"
if [ ! -d "$ROOT/third_party/scx/.git" ]; then
  git clone --depth 1 https://github.com/sched-ext/scx.git "$ROOT/third_party/scx"
fi
if [ -f "$ROOT/scripts/SCX_COMMIT" ]; then
  want="$(cat "$ROOT/scripts/SCX_COMMIT")"
  have="$(git -C "$ROOT/third_party/scx" rev-parse HEAD)"
  [ "$want" = "$have" ] || echo "warning: scx at $have, pinned $want (git -C third_party/scx fetch --depth 1 origin $want && git checkout $want)"
else
  git -C "$ROOT/third_party/scx" rev-parse HEAD > "$ROOT/scripts/SCX_COMMIT"
fi

echo "== libbpf (static, pinned; bpftool skeletons need >= 1.5, distro has 1.3)"
LIBBPF_TAG=v1.7.0
if [ ! -d "$ROOT/third_party/libbpf/.git" ]; then
  git clone -q --depth 1 --branch "$LIBBPF_TAG" https://github.com/libbpf/libbpf.git "$ROOT/third_party/libbpf"
fi
if [ ! -f "$ROOT/third_party/libbpf/dest/lib/libbpf.a" ]; then
  make -s -C "$ROOT/third_party/libbpf/src" BUILD_STATIC_ONLY=1 \
    OBJDIR="$ROOT/third_party/libbpf/build" DESTDIR="$ROOT/third_party/libbpf/dest" PREFIX=/ LIBDIR=/lib install
fi

echo "== vmlinux.h"
mkdir -p "$ROOT/build"
bpftool btf dump file /sys/kernel/btf/vmlinux format c > "$ROOT/build/vmlinux.h"

echo "== kernel example schedulers (reference only)"
mkdir -p "$ROOT/third_party/kernel-examples"
for f in scx_simple.bpf.c scx_simple.c scx_qmap.bpf.c include/scx/user_exit_info.h; do
  [ -f "$ROOT/third_party/kernel-examples/$(basename "$f")" ] || \
    curl -sfL "https://raw.githubusercontent.com/torvalds/linux/v7.0/tools/sched_ext/$f" -o "$ROOT/third_party/kernel-examples/$(basename "$f")"
done

echo "== checks"
fail=0
for t in clang bpftool bpftrace stress-ng; do command -v "$t" >/dev/null || { echo "missing: $t"; fail=1; }; done
[ -f /usr/include/bpf/libbpf.h ] || { echo "missing: libbpf-dev"; fail=1; }
[ -f "$ROOT/third_party/libbpf/dest/lib/libbpf.a" ] || { echo "missing: vendored libbpf"; fail=1; }
[ -f /usr/include/jansson.h ] || { echo "missing: libjansson-dev"; fail=1; }
[ -d "$ROOT/third_party/scx/scheds/include/scx" ] || { echo "missing: scx headers"; fail=1; }
grep -q CONFIG_SCHED_CLASS_EXT=y "/boot/config-$(uname -r)" || { echo "kernel lacks CONFIG_SCHED_CLASS_EXT"; fail=1; }
[ $fail -eq 0 ] && echo "setup ok" || { echo "setup incomplete"; exit 1; }
