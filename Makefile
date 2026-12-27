CC ?= gcc
SOCKETCAN ?= 1
BUILD_DIR ?= build-make

CFLAGS_BASE := -std=c11 -Wall -Wextra -Wpedantic -Werror \
	-Wconversion -Wsign-conversion -Wshadow -Wstrict-prototypes
CFLAGS_SAN := $(CFLAGS_BASE) -fsanitize=address,undefined -fno-omit-frame-pointer
CFLAGS_OPT := -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror

INCLUDES := \
	-Ifirmware/common/include \
	-Ifirmware/ecu_engine \
	-Ifirmware/ecu_transmission \
	-Ifirmware/ecu_abs \
	-Ifirmware/ecu_dashboard \
	-Ifirmware/ecu_gateway \
	-Ifirmware/ecu_security \
	-Isimulation/include \
	-Iplatform/linux

CORE_SRCS := \
	firmware/common/src/autocore_e2e.c \
	firmware/common/src/autocore_can_inmem.c \
	firmware/common/src/autocore_can_codec.c \
	firmware/common/src/autocore_ecu_common.c \
	firmware/ecu_engine/ecu_engine.c \
	firmware/ecu_transmission/ecu_tcu.c \
	firmware/ecu_abs/ecu_abs.c \
	firmware/ecu_dashboard/ecu_dashboard.c \
	firmware/ecu_gateway/ecu_gateway.c \
	firmware/ecu_security/ecu_security.c \
	simulation/src/autocore_control_plane.c \
	simulation/src/autocore_plant.c \
	simulation/src/autocore_fault_injector.c \
	simulation/src/autocore_sim_engine.c

ifeq ($(SOCKETCAN),1)
RUNNER_FLAGS := -DAUTOCORE_WITH_SOCKETCAN
RUNNER_EXTRA := platform/linux/autocore_can_socketcan.c
else
RUNNER_FLAGS :=
RUNNER_EXTRA :=
endif

.PHONY: all runner runner-opt test test-san bench validate pycheck clean

all: runner test-san

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

runner: $(BUILD_DIR)
	$(CC) $(CFLAGS_SAN) $(RUNNER_FLAGS) $(INCLUDES) $(CORE_SRCS) $(RUNNER_EXTRA) simulation/autocore_runner.c -o $(BUILD_DIR)/autocore_runner

runner-opt: $(BUILD_DIR)
	$(CC) $(CFLAGS_OPT) $(RUNNER_FLAGS) $(INCLUDES) $(CORE_SRCS) $(RUNNER_EXTRA) simulation/autocore_runner.c -o $(BUILD_DIR)/autocore_runner

test-san: $(BUILD_DIR)
	$(CC) $(CFLAGS_SAN) $(INCLUDES) $(CORE_SRCS) testing/unit/test_system_integration.c -o $(BUILD_DIR)/test_system_integration
	./$(BUILD_DIR)/test_system_integration

bench: $(BUILD_DIR)
	$(CC) $(CFLAGS_OPT) $(INCLUDES) $(CORE_SRCS) testing/unit/test_system_integration.c -o $(BUILD_DIR)/test_system_integration_O2
	./$(BUILD_DIR)/test_system_integration_O2

test: validate test-san pycheck

validate:
	python3 scripts/validate_configs.py

pycheck:
	python3 -m py_compile monitoring/backend/ipc_client.py monitoring/backend/app.py

clean:
	rm -rf $(BUILD_DIR)
