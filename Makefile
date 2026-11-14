# scx_percept build
SCX_INCLUDE ?= third_party/scx/scheds/include
# scx headers need the vmlinux.h shipped with scx (newer kernel structs such as
# scx_cmask); CO-RE relocates against the running kernel at load time.
SCX_VMLINUX ?= third_party/scx/scheds/vmlinux
# bpftool (v7.7, libbpf 1.7) emits skeletons that need libbpf >= 1.5; Ubuntu ships
# 1.3, so setup.sh builds a pinned static libbpf under third_party/libbpf.
LIBBPF_DIR ?= third_party/libbpf/dest
LIBBPF_A := $(LIBBPF_DIR)/lib/libbpf.a
BUILD := build
BPFTOOL ?= bpftool
CLANG ?= clang
CC ?= cc
ARCH := $(shell uname -m | sed 's/x86_64/x86/' | sed 's/aarch64/arm64/')

BPF_CFLAGS := -g -O2 -target bpf -D__TARGET_ARCH_$(ARCH) -mcpu=v3 -Wall \
	-I $(LIBBPF_DIR)/include -I $(SCX_VMLINUX) -I src -I $(SCX_INCLUDE) -I $(SCX_INCLUDE)/bpf-compat \
	-I /usr/include/$(shell uname -m)-linux-gnu
CFLAGS ?= -g -O2 -Wall
INCLUDES := -I $(LIBBPF_DIR)/include -I $(BUILD) -I src -I $(SCX_INCLUDE)
LDLIBS := $(LIBBPF_A) -lelf -lz -ljansson

# userspace sources shared with tests: everything in src/ except the loader
HDRS := $(wildcard src/*.h)
LIB_SRCS := $(filter-out src/scx_percept.c %.bpf.c,$(wildcard src/*.c))
TEST_SRCS := $(wildcard tests/test_*.c)
TEST_BINS := $(patsubst tests/%.c,$(BUILD)/%,$(TEST_SRCS))

.PHONY: all test clean

all: $(BUILD)/scx_percept $(BUILD)/fg_probe

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/scx_percept.bpf.o: src/scx_percept.bpf.c $(HDRS) | $(BUILD)
	$(CLANG) $(BPF_CFLAGS) -c $< -o $@

$(BUILD)/scx_percept.skel.h: $(BUILD)/scx_percept.bpf.o
	$(BPFTOOL) gen skeleton $< name scx_percept > $@

$(BUILD)/scx_percept: src/scx_percept.c $(HDRS) $(BUILD)/scx_percept.skel.h $(LIB_SRCS) $(LIBBPF_A)
	$(CC) $(CFLAGS) $(INCLUDES) src/scx_percept.c $(LIB_SRCS) -o $@ $(LDLIBS)

$(BUILD)/fg_probe: eval/fg_probe.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o $@

$(BUILD)/test_%: tests/test_%.c $(LIB_SRCS) $(HDRS) | $(BUILD)
	$(CC) $(CFLAGS) $(INCLUDES) $< $(LIB_SRCS) -o $@ $(LDLIBS)

test: $(TEST_BINS)
	@status=0; \
	for t in $(TEST_BINS); do \
		echo "== $$t"; \
		if ! ./$$t; then status=1; fi; \
	done; \
	for t in $(wildcard tests/test_*.py); do \
		echo "== $$t"; \
		if ! python3 $$t > $(BUILD)/pytest.log 2>&1; then status=1; fi; \
		tail -1 $(BUILD)/pytest.log; \
	done; \
	[ -n "$(TEST_BINS)" ] || echo "no tests yet"; \
	exit $$status

clean:
	rm -rf $(BUILD)/scx_percept $(BUILD)/fg_probe $(BUILD)/scx_percept.bpf.o $(BUILD)/scx_percept.skel.h $(TEST_BINS)
