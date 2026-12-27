#include "autocore_can_codec.h"
#include "autocore_can_inmem.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void test_crc8_j1850_known_vectors_and_id_binding(void) {
    const uint8_t zero = 0x00U;
    const uint8_t ff = 0xFFU;
    const uint8_t check_vec[9] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };

    TEST_ASSERT_EQUAL_HEX8(0x3BU, autocore_crc8_j1850(&zero, 1U));
    TEST_ASSERT_EQUAL_HEX8(0xFFU, autocore_crc8_j1850(&ff, 1U));
    TEST_ASSERT_EQUAL_HEX8(0x4BU, autocore_crc8_j1850(check_vec, sizeof(check_vec)));

    const uint8_t payload[7] = { 0x10U, 0x20U, 0x30U, 0x40U, 0x01U, 0x00U, 0x05U };
    TEST_ASSERT_NOT_EQUAL_HEX8(autocore_e2e_frame_crc(0x100U, payload),
                               autocore_e2e_frame_crc(0x101U, payload));
}

static void test_e2e_counter_rollover_lost_repeated_replay_and_bitflip(void) {
    autocore_e2e_tx_t tx;
    autocore_e2e_rx_t rx;
    autocore_e2e_tx_init(&tx);
    autocore_e2e_rx_init(&rx, 3U);

    autocore_can_frame_t saved_first = {0};
    autocore_can_frame_t last_frame = {0};

    for (uint8_t i = 0U; i < 18U; ++i) {
        autocore_can_frame_t f = { .can_id = 0x100U, .dlc = 8U };
        f.data[0] = i;
        TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_e2e_tx_protect(&tx, &f));

        const autocore_e2e_status_t st = autocore_e2e_rx_check(&rx, &f);
        if (i == 0U) {
            TEST_ASSERT_EQUAL_INT(AUTOCORE_E2E_INITIAL, st);
            saved_first = f;
        } else {
            TEST_ASSERT_EQUAL_INT(AUTOCORE_E2E_OK, st);
        }
        last_frame = f;
    }

    /* Exact duplicate -> REPEATED */
    TEST_ASSERT_EQUAL_INT(AUTOCORE_E2E_REPEATED, autocore_e2e_rx_check(&rx, &last_frame));

    /* Skip 1 frame (delta=2 <= max_delta=3) -> LOST_SEQ */
    autocore_can_frame_t skip1 = { .can_id = 0x100U, .dlc = 8U };
    autocore_can_frame_t skip2 = { .can_id = 0x100U, .dlc = 8U };
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_e2e_tx_protect(&tx, &skip1));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_e2e_tx_protect(&tx, &skip2));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_E2E_LOST_SEQ, autocore_e2e_rx_check(&rx, &skip2));

    /* Replay old frame -> WRONG_SEQ (delta exceeds max_delta) */
    TEST_ASSERT_EQUAL_INT(AUTOCORE_E2E_WRONG_SEQ, autocore_e2e_rx_check(&rx, &saved_first));

    /* Single-bit corruption -> CRC_ERROR */
    saved_first.data[0] ^= 0x01U;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_E2E_CRC_ERROR, autocore_e2e_rx_check(&rx, &saved_first));
}

static void test_brake_abs_and_wheel_speeds_codecs(void) {
    autocore_e2e_tx_t tx_abs, tx_wh;
    autocore_e2e_rx_t rx_abs, rx_wh;
    autocore_e2e_tx_init(&tx_abs);
    autocore_e2e_tx_init(&tx_wh);
    autocore_e2e_rx_init(&rx_abs, 3U);
    autocore_e2e_rx_init(&rx_wh, 3U);

    const autocore_msg_brake_abs_status_t abs_in = {
        .brake_pressure_x10 = 1125U,
        .vehicle_ref_speed_x100 = 8450U,
        .wheel_lock_mask = 0x05U,
        .sensor_fault_mask = 0x02U,
        .abs_active = true,
        .abs_warning_lamp = true
    };
    autocore_can_frame_t frame;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_encode_brake_abs_status(&abs_in, &tx_abs, &frame));

    autocore_msg_brake_abs_status_t abs_out;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_decode_brake_abs_status(&frame, &rx_abs, NULL, &abs_out));
    TEST_ASSERT_EQUAL_UINT16(1125U, abs_out.brake_pressure_x10);
    TEST_ASSERT_EQUAL_UINT16(8450U, abs_out.vehicle_ref_speed_x100);
    TEST_ASSERT_EQUAL_UINT8(0x05U, abs_out.wheel_lock_mask);
    TEST_ASSERT_EQUAL_UINT8(0x02U, abs_out.sensor_fault_mask);
    TEST_ASSERT_TRUE(abs_out.abs_active);
    TEST_ASSERT_TRUE(abs_out.abs_warning_lamp);

    const autocore_msg_wheel_speeds_t wh_in = {
        .fl_x10 = 1234U,
        .fr_x10 = 1236U,
        .rl_x10 = AUTOCORE_SNA_U12,
        .rr_x10 = 0U
    };
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_encode_wheel_speeds(&wh_in, &tx_wh, &frame));

    autocore_msg_wheel_speeds_t wh_out;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_decode_wheel_speeds(&frame, &rx_wh, NULL, &wh_out));
    TEST_ASSERT_EQUAL_UINT16(1234U, wh_out.fl_x10);
    TEST_ASSERT_EQUAL_UINT16(1236U, wh_out.fr_x10);
    TEST_ASSERT_EQUAL_UINT16(AUTOCORE_SNA_U12, wh_out.rl_x10);
    TEST_ASSERT_EQUAL_UINT16(0U, wh_out.rr_x10);

    autocore_msg_wheel_speeds_t wh_bad = wh_in;
    wh_bad.fl_x10 = 3001U;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_ERR_OUT_OF_RANGE,
                          autocore_encode_wheel_speeds(&wh_bad, &tx_wh, &frame));
}

static void test_engine_and_thermal_codecs(void) {
    autocore_e2e_tx_t tx;
    autocore_e2e_rx_t rx;
    autocore_e2e_tx_init(&tx);
    autocore_e2e_rx_init(&rx, 3U);

    const autocore_msg_engine_status_t st_in = {
        .rpm_x4 = 12000U,
        .throttle_x2 = 91U,
        .load_x2 = 136U,
        .engine_state = 2U,
        .fault_flags = 0x02U
    };
    autocore_can_frame_t frame;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_encode_engine_status(&st_in, &tx, &frame));

    autocore_msg_engine_status_t st_out;
    autocore_e2e_status_t e2e = AUTOCORE_E2E_CRC_ERROR;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_decode_engine_status(&frame, &rx, &e2e, &st_out));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_E2E_INITIAL, e2e);
    TEST_ASSERT_EQUAL_UINT16(12000U, st_out.rpm_x4);
    TEST_ASSERT_EQUAL_UINT8(91U, st_out.throttle_x2);
    TEST_ASSERT_EQUAL_UINT8(136U, st_out.load_x2);
    TEST_ASSERT_EQUAL_UINT8(2U, st_out.engine_state);
    TEST_ASSERT_EQUAL_UINT8(0x02U, st_out.fault_flags);

    autocore_msg_engine_status_t st_bad = st_in;
    st_bad.throttle_x2 = 201U;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_ERR_OUT_OF_RANGE,
                          autocore_encode_engine_status(&st_bad, &tx, &frame));

    autocore_e2e_tx_init(&tx);
    autocore_e2e_rx_init(&rx, 3U);
    const autocore_msg_engine_thermal_t th_in = {
        .coolant_temp_raw = 132U, /* 92 degC */
        .oil_temp_raw = 145U,     /* 105 degC */
        .fuel_rate_x100 = 645U    /* 6.45 L/h */
    };
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_encode_engine_thermal(&th_in, &tx, &frame));

    autocore_msg_engine_thermal_t th_out;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_decode_engine_thermal(&frame, &rx, NULL, &th_out));
    TEST_ASSERT_EQUAL_UINT8(132U, th_out.coolant_temp_raw);
    TEST_ASSERT_EQUAL_UINT8(145U, th_out.oil_temp_raw);
    TEST_ASSERT_EQUAL_UINT16(645U, th_out.fuel_rate_x100);
}

static void test_tcu_dashboard_heartbeat_security_codecs(void) {
    autocore_e2e_tx_t tx;
    autocore_e2e_rx_t rx;
    autocore_can_frame_t frame;

    /* TCU */
    autocore_e2e_tx_init(&tx);
    autocore_e2e_rx_init(&rx, 3U);
    const autocore_msg_tcu_status_t tcu_in = {
        .actual_gear = AUTOCORE_GEAR_3,
        .target_gear = AUTOCORE_GEAR_4,
        .shift_mode = AUTOCORE_SHIFT_MODE_D,
        .shift_in_progress = true,
        .tcu_degraded = false,
        .shift_rejected = true,
        .output_shaft_speed_x2 = 4200U
    };
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_encode_tcu_status(&tcu_in, &tx, &frame));
    autocore_msg_tcu_status_t tcu_out;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_decode_tcu_status(&frame, &rx, NULL, &tcu_out));
    TEST_ASSERT_EQUAL_UINT8(AUTOCORE_GEAR_3, tcu_out.actual_gear);
    TEST_ASSERT_EQUAL_UINT8(AUTOCORE_GEAR_4, tcu_out.target_gear);
    TEST_ASSERT_TRUE(tcu_out.shift_in_progress);
    TEST_ASSERT_FALSE(tcu_out.tcu_degraded);
    TEST_ASSERT_TRUE(tcu_out.shift_rejected);
    TEST_ASSERT_EQUAL_UINT16(4200U, tcu_out.output_shaft_speed_x2);

    /* Dashboard */
    autocore_e2e_tx_init(&tx);
    autocore_e2e_rx_init(&rx, 3U);
    const autocore_msg_dashboard_status_t dash_in = {
        .warning_lamp_mask = 0x11U,
        .comm_timeout_mask = 0x01U,
        .active_dtc_count = 3U,
        .displayed_speed_x100 = AUTOCORE_SNA_U16
    };
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_encode_dashboard_status(&dash_in, &tx, &frame));
    autocore_msg_dashboard_status_t dash_out;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_decode_dashboard_status(&frame, &rx, NULL, &dash_out));
    TEST_ASSERT_EQUAL_UINT8(0x11U, dash_out.warning_lamp_mask);
    TEST_ASSERT_EQUAL_UINT8(0x01U, dash_out.comm_timeout_mask);
    TEST_ASSERT_EQUAL_UINT16(3U, dash_out.active_dtc_count);
    TEST_ASSERT_EQUAL_UINT16(AUTOCORE_SNA_U16, dash_out.displayed_speed_x100);

    /* Heartbeat (preserves reset_reason in high nibble of byte 6) */
    autocore_e2e_tx_init(&tx);
    autocore_e2e_rx_init(&rx, 3U);
    const autocore_msg_heartbeat_t hb_in = {
        .health_state = AUTOCORE_HEALTH_DEGRADED,
        .active_dtc_count = 2U,
        .uptime_s = 1234U,
        .rx_err_count = 5U,
        .tx_drop_count = 1U,
        .reset_reason = 1U
    };
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_encode_heartbeat(0x410U, &hb_in, &tx, &frame));
    autocore_msg_heartbeat_t hb_out;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_decode_heartbeat(&frame, &rx, NULL, &hb_out));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_HEALTH_DEGRADED, hb_out.health_state);
    TEST_ASSERT_EQUAL_UINT16(1234U, hb_out.uptime_s);
    TEST_ASSERT_EQUAL_UINT8(1U, hb_out.reset_reason);

    /* Security Summary (preserves confirmed_attack in high nibble of byte 6) */
    autocore_e2e_tx_init(&tx);
    autocore_e2e_rx_init(&rx, 3U);
    const autocore_msg_security_summary_t sec_in = {
        .max_severity = AUTOCORE_SEC_SEV_CRITICAL,
        .category = AUTOCORE_SEC_CAT_SPOOF,
        .bus_id = AUTOCORE_BUS_CHASSIS,
        .offending_can_id = 0x100U,
        .active_incidents = 4U,
        .confirmed_attack = true
    };
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_encode_security_summary(&sec_in, &tx, &frame));
    autocore_msg_security_summary_t sec_out;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_decode_security_summary(&frame, &rx, NULL, &sec_out));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_SEC_SEV_CRITICAL, sec_out.max_severity);
    TEST_ASSERT_EQUAL_INT(AUTOCORE_SEC_CAT_SPOOF, sec_out.category);
    TEST_ASSERT_EQUAL_HEX16(0x100U, sec_out.offending_can_id);
    TEST_ASSERT_TRUE(sec_out.confirmed_attack);
}

static void test_uds_light_single_frame_codec(void) {
    const autocore_uds_sf_t req = {
        .len = 3U,
        .payload = { AUTOCORE_UDS_SID_READ_DTC, 0x02U, 0xFFU }
    };
    autocore_can_frame_t frame;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_encode_uds_sf(0x7E0U, &req, &frame));
    TEST_ASSERT_EQUAL_HEX8(0x03U, frame.data[0]);
    TEST_ASSERT_EQUAL_HEX8(AUTOCORE_UDS_PAD_BYTE, frame.data[7]);

    autocore_uds_sf_t out;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_decode_uds_sf(&frame, &out));
    TEST_ASSERT_EQUAL_UINT8(3U, out.len);
    TEST_ASSERT_EQUAL_HEX8(0x19U, out.payload[0]);
    TEST_ASSERT_EQUAL_HEX8(0x02U, out.payload[1]);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, out.payload[2]);

    /* Reject multi-frame First Frame PCI (0x10) explicitly */
    frame.data[0] = 0x10U;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_ERR_NOT_SUPPORTED, autocore_decode_uds_sf(&frame, &out));

    /* Reject non-UDS ID */
    TEST_ASSERT_EQUAL_INT(AUTOCORE_ERR_INVALID_ID, autocore_encode_uds_sf(0x100U, &req, &frame));
}

static void test_inmem_arbitration_filter_listen_only_and_isolation(void) {
    autocore_inmem_bus_t bus;
    autocore_inmem_bus_init(&bus);
    autocore_inmem_bus_set_time(&bus, 10000ULL);

    autocore_can_iface_t engine, tcu, ids_tap, abs_chassis;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK,
        autocore_inmem_attach(&bus, AUTOCORE_ECU_ENGINE, AUTOCORE_BUS_POWERTRAIN, false, false, &engine));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK,
        autocore_inmem_attach(&bus, AUTOCORE_ECU_TCU, AUTOCORE_BUS_POWERTRAIN, false, false, &tcu));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK,
        autocore_inmem_attach(&bus, AUTOCORE_ECU_SECURITY, AUTOCORE_BUS_POWERTRAIN, true, false, &ids_tap));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK,
        autocore_inmem_attach(&bus, AUTOCORE_ECU_ABS, AUTOCORE_BUS_CHASSIS, false, false, &abs_chassis));

    const autocore_can_filter_t f = { .id = 0x100U, .mask = 0x7FFU };
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_can_set_filters(&tcu, &f, 1U));

    const autocore_can_frame_t illegal = { .can_id = 0x100U, .dlc = 0U };
    TEST_ASSERT_EQUAL_INT(AUTOCORE_ERR_PERMISSION, autocore_can_send(&ids_tap, &illegal));

    autocore_can_frame_t low_prio = { .can_id = 0x410U, .dlc = 1U, .data = { 0xAAU } };
    autocore_can_frame_t hi_1 = { .can_id = 0x100U, .dlc = 1U, .data = { 0x11U } };
    autocore_can_frame_t hi_2 = { .can_id = 0x100U, .dlc = 1U, .data = { 0x22U } };
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_can_send(&engine, &low_prio));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_can_send(&engine, &hi_1));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_can_send(&engine, &hi_2));

    TEST_ASSERT_EQUAL_UINT64(3U, autocore_inmem_dispatch_all(&bus, 10U));

    autocore_can_frame_t rx;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_can_recv(&ids_tap, &rx));
    TEST_ASSERT_EQUAL_HEX16(0x100U, rx.can_id);
    TEST_ASSERT_EQUAL_HEX8(0x11U, rx.data[0]);
    TEST_ASSERT_EQUAL_UINT64(10000ULL, rx.timestamp_us);

    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_can_recv(&ids_tap, &rx));
    TEST_ASSERT_EQUAL_HEX16(0x100U, rx.can_id);
    TEST_ASSERT_EQUAL_HEX8(0x22U, rx.data[0]);

    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_can_recv(&ids_tap, &rx));
    TEST_ASSERT_EQUAL_HEX16(0x410U, rx.can_id);

    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_can_recv(&tcu, &rx));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_can_recv(&tcu, &rx));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_ERR_EMPTY, autocore_can_recv(&tcu, &rx));

    TEST_ASSERT_EQUAL_INT(AUTOCORE_ERR_EMPTY, autocore_can_recv(&abs_chassis, &rx));

    autocore_can_close(&tcu);
    autocore_can_close(&ids_tap);
    autocore_can_close(&engine);
    autocore_can_close(&abs_chassis);
}

static void test_inmem_rx_overflow_drop_counter_and_loopback(void) {
    autocore_inmem_bus_t bus;
    autocore_inmem_bus_init(&bus);

    autocore_can_iface_t sender, receiver;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK,
        autocore_inmem_attach(&bus, AUTOCORE_ECU_ENGINE, AUTOCORE_BUS_POWERTRAIN, false, true, &sender));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK,
        autocore_inmem_attach(&bus, AUTOCORE_ECU_TCU, AUTOCORE_BUS_POWERTRAIN, false, false, &receiver));

    for (size_t i = 0U; i < AUTOCORE_INMEM_RX_QUEUE_SIZE + 5U; ++i) {
        autocore_can_frame_t f = { .can_id = 0x100U, .dlc = 1U, .data = { (uint8_t)i } };
        TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_can_send(&sender, &f));
        TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_inmem_dispatch_one(&bus));
    }

    uint64_t rx_dropped = 0U;
    uint64_t tx_accepted = 0U;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_inmem_node_stats(&receiver, &rx_dropped, NULL));
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_inmem_node_stats(&sender, NULL, &tx_accepted));
    TEST_ASSERT_EQUAL_UINT64(5U, rx_dropped);
    TEST_ASSERT_EQUAL_UINT64(AUTOCORE_INMEM_RX_QUEUE_SIZE + 5U, tx_accepted);

    /* Loopback sender also received frames and overflowed by 5 */
    uint64_t loopback_dropped = 0U;
    TEST_ASSERT_EQUAL_INT(AUTOCORE_OK, autocore_inmem_node_stats(&sender, &loopback_dropped, NULL));
    TEST_ASSERT_EQUAL_UINT64(5U, loopback_dropped);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_crc8_j1850_known_vectors_and_id_binding);
    RUN_TEST(test_e2e_counter_rollover_lost_repeated_replay_and_bitflip);
    RUN_TEST(test_brake_abs_and_wheel_speeds_codecs);
    RUN_TEST(test_engine_and_thermal_codecs);
    RUN_TEST(test_tcu_dashboard_heartbeat_security_codecs);
    RUN_TEST(test_uds_light_single_frame_codec);
    RUN_TEST(test_inmem_arbitration_filter_listen_only_and_isolation);
    RUN_TEST(test_inmem_rx_overflow_drop_counter_and_loopback);
    return UNITY_END();
}
