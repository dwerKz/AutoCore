#!/usr/bin/env bash
set -euo pipefail

BUILD_DIR="${1:-build}"
case "${BUILD_DIR}" in
    /*) BIN_DIR="${BUILD_DIR}" ;;
    *)  BIN_DIR="./${BUILD_DIR}" ;;
esac

echo "[1/4] Validating DBC & JSON configs..."
python3 scripts/validate_configs.py

echo "[2/4] Syntax-checking Python monitoring backend..."
python3 -m py_compile monitoring/backend/ipc_client.py monitoring/backend/app.py

if command -v cmake >/dev/null 2>&1; then
    echo "[3/4] Configuring & building with CMake (C11, -Werror, ASan+UBSan)..."
    cmake -S . -B "${BUILD_DIR}" \
        -DAUTOCORE_ENABLE_SANITIZERS=ON \
        -DAUTOCORE_BUILD_TESTS=ON
    cmake --build "${BUILD_DIR}" --parallel
    echo "[4/4] Running CTest & CLI smoke check..."
    ctest --test-dir "${BUILD_DIR}" --output-on-failure
    "${BIN_DIR}/autocore_runner" --scenario normal_drive --duration-ms 2000
else
    echo "[3/4] CMake not found; falling back to Make/GCC strict build (ASan+UBSan)..."
    if command -v make >/dev/null 2>&1; then
        make BUILD_DIR="${BUILD_DIR}" runner test-san
    else
        mkdir -p "${BUILD_DIR}"
        gcc -std=c11 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wsign-conversion -Wshadow -Wstrict-prototypes \
            -fsanitize=address,undefined -fno-omit-frame-pointer \
            -Ifirmware/common/include -Ifirmware/ecu_engine -Ifirmware/ecu_transmission \
            -Ifirmware/ecu_abs -Ifirmware/ecu_dashboard -Ifirmware/ecu_gateway \
            -Ifirmware/ecu_security -Isimulation/include -Iplatform/linux \
            firmware/common/src/autocore_e2e.c firmware/common/src/autocore_can_inmem.c \
            firmware/common/src/autocore_can_codec.c firmware/common/src/autocore_ecu_common.c \
            firmware/ecu_engine/ecu_engine.c firmware/ecu_transmission/ecu_tcu.c \
            firmware/ecu_abs/ecu_abs.c firmware/ecu_dashboard/ecu_dashboard.c \
            firmware/ecu_gateway/ecu_gateway.c firmware/ecu_security/ecu_security.c \
            simulation/src/autocore_control_plane.c simulation/src/autocore_plant.c \
            simulation/src/autocore_fault_injector.c simulation/src/autocore_sim_engine.c \
            testing/unit/test_system_integration.c -o "${BUILD_DIR}/test_system_integration"
        gcc -std=c11 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wsign-conversion -Wshadow -Wstrict-prototypes \
            -fsanitize=address,undefined -fno-omit-frame-pointer -DAUTOCORE_WITH_SOCKETCAN \
            -Ifirmware/common/include -Ifirmware/ecu_engine -Ifirmware/ecu_transmission \
            -Ifirmware/ecu_abs -Ifirmware/ecu_dashboard -Ifirmware/ecu_gateway \
            -Ifirmware/ecu_security -Isimulation/include -Iplatform/linux \
            firmware/common/src/autocore_e2e.c firmware/common/src/autocore_can_inmem.c \
            firmware/common/src/autocore_can_codec.c firmware/common/src/autocore_ecu_common.c \
            firmware/ecu_engine/ecu_engine.c firmware/ecu_transmission/ecu_tcu.c \
            firmware/ecu_abs/ecu_abs.c firmware/ecu_dashboard/ecu_dashboard.c \
            firmware/ecu_gateway/ecu_gateway.c firmware/ecu_security/ecu_security.c \
            simulation/src/autocore_control_plane.c simulation/src/autocore_plant.c \
            simulation/src/autocore_fault_injector.c simulation/src/autocore_sim_engine.c \
            platform/linux/autocore_can_socketcan.c simulation/autocore_runner.c \
            -o "${BUILD_DIR}/autocore_runner"
        "${BIN_DIR}/test_system_integration"
    fi
    echo "[4/4] Running CLI smoke check..."
    "${BIN_DIR}/autocore_runner" --scenario normal_drive --duration-ms 2000
fi
