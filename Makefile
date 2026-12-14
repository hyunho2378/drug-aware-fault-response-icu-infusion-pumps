# Drug-Aware Fault Response for ICU Infusion Pumps: build for QNX Neutrino 8.0.
#
#   source ~/qnx800/qnxsdp-env.sh
#   make                 # aarch64le (default, matches the QEMU image)
#   make ARCH=x86_64     # x86_64 target
#   make test            # host unit tests (plain cc)
#
ARCH   ?= aarch64le
QCC    ?= qcc
VARIANT = gcc_nto$(ARCH)
OUT     = build/$(ARCH)
CFLAGS ?= -O2 -g -Wall -Wextra -std=gnu11
COMMON  = src/common/lf_util.c

BINS = $(OUT)/inf-plant $(OUT)/inf-ctl $(OUT)/inf-safety $(OUT)/inf-gateway $(OUT)/inf-chaos

all: $(BINS)

$(OUT):
	mkdir -p $(OUT)

$(OUT)/inf-plant: src/plant/plant.c $(COMMON) src/common/lf_common.h | $(OUT)
	$(QCC) -V$(VARIANT) $(CFLAGS) -o $@ src/plant/plant.c $(COMMON) -lm

$(OUT)/inf-ctl: src/ctl/ctl.c src/ctl/pid.h $(COMMON) src/common/lf_common.h | $(OUT)
	$(QCC) -V$(VARIANT) $(CFLAGS) -o $@ src/ctl/ctl.c src/common/lf_ledger.c $(COMMON) -lm

$(OUT)/inf-safety: src/safety/safety.c src/common/lf_ledger.c src/common/lf_ledger.h src/common/lf_drugs.h $(COMMON) src/common/lf_common.h | $(OUT)
	$(QCC) -V$(VARIANT) $(CFLAGS) -o $@ src/safety/safety.c src/common/lf_ledger.c $(COMMON) -lslog2

$(OUT)/inf-gateway: src/gateway/gateway.c $(COMMON) src/common/lf_common.h | $(OUT)
	$(QCC) -V$(VARIANT) $(CFLAGS) -o $@ src/gateway/gateway.c $(COMMON) -lsocket

$(OUT)/inf-chaos: src/chaos/chaos.c $(COMMON) src/common/lf_common.h | $(OUT)
	$(QCC) -V$(VARIANT) $(CFLAGS) -o $@ src/chaos/chaos.c $(COMMON)

test:
	mkdir -p build
	cc -O1 -Wall -Wextra -std=gnu11 -o build/test_pid tests/test_pid.c -lm && ./build/test_pid
	cc -O1 -Wall -Wextra -Werror -std=gnu11 -o build/test_ledger tests/host/test_ledger.c src/common/lf_ledger.c && ./build/test_ledger
	cc -O1 -Wall -Wextra -Werror -std=gnu11 -o build/test_motor tests/host/test_motor_limit.c && ./build/test_motor

clean:
	rm -rf build

.PHONY: all test clean
