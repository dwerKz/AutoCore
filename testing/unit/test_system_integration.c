#define _POSIX_C_SOURCE 200809L

#include "autocore_sim_engine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int g_tests_run = 0;
static int g_tests_failed = 0;
static int g_cur_failed = 0;

#define AC_CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "  FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        g_cur_failed = 1; \
    } \
} while (0)

#define RUN_TEST(fn) do { \
    g_tests_run++; \
    g_cur_failed = 0; \
    fn(); \
    if (g_cur_failed) { \
        g_tests_failed++; \
        fprintf(stderr, "[FAIL] %s\n", #fn); \
    } else { \
        printf("[PASS] %s\n", #fn); \
    } \
} while (0)

static double monotonic_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0.0;
    }
    return ((double)ts.tv_sec * 1000.0) + ((double)ts.tv_nsec / 1e6);
}

static void test_normal_drive_and_gateway_routing(void) {
    static autocore_sim_t sim;
    AC_CHECK(autocore_sim_init(&sim) == AUTOCORE_OK, "sim init");
    AC_CHECK(autocore_sim_load_scenario(&sim, "normal_drive"), "load normal_drive");
    autocore_sim_run_ms(&sim, 6000U);

    autocore_telemetry_t t;
    autocore_sim_get_telemetry(&sim, &t);

    AC_CHECK(t.vehicle_speed_kmh > 30.0f, "vehicle accelerates > 30 km/h");
    AC_CHECK(t.engine_rpm > 1000.0f, "engine RPM > 1000");
    AC_CHECK(t.actual_gear >= (uint8_t)AUTOCORE_GEAR_2, "TCU upshifted to at least gear 2");
    AC_CHECK(t.gw_fwd_pt_ch > 100U, "gateway forwarded PT->CH frames");
    AC_CHECK(t.gw_fwd_ch_pt > 200U, "gateway forwarded CH->PT frames");
    AC_CHECK(t.gw_drop_policy == 84U, "policy drops == exact 84 local-only CH frames (0x400/413/415/500 in 6s)");
    AC_CHECK(t.gw_drop_rate == 0U, "no rate-limit drops in normal drive");
    AC_CHECK(t.comm_timeout_mask == 0U, "no comm timeouts in normal drive");
    AC_CHECK(t.sec_confirmed_attacks == 0U, "no false confirmed attacks in normal drive");
    for (size_t i = 0U; i < 6U; ++i) {
        AC_CHECK(t.ecu_health[i] == (uint8_t)AUTOCORE_HEALTH_OPERATIONAL, "all 6 ECUs OPERATIONAL");
    }
}

static void test_pause_freezes_clock_no_false_timeout(void) {
    static autocore_sim_t sim;
    AC_CHECK(autocore_sim_init(&sim) == AUTOCORE_OK, "sim init");
    sim.ctrl.driver.throttle_pct = 35.0f;
    autocore_sim_run_ms(&sim, 500U);

    const autocore_time_us_t t_before = sim.sim_time_us;
    sim.ctrl.paused = true;
    autocore_sim_run_ms(&sim, 5000U);
    AC_CHECK(sim.sim_time_us == t_before, "SIM_TICK frozen during pause");
    AC_CHECK(sim.dash.comm_timeout_mask == 0U, "no false dashboard timeout during pause");

    sim.ctrl.paused = false;
    autocore_sim_run_ms(&sim, 500U);
    AC_CHECK(sim.sim_time_us == (t_before + 500000ULL), "SIM_TICK resumes cleanly");
    AC_CHECK(sim.dash.comm_timeout_mask == 0U, "still no timeout after resume");
}

static void test_abs_ice_braking_and_wheel_sensor_fault(void) {
    static autocore_sim_t sim;
    AC_CHECK(autocore_sim_init(&sim) == AUTOCORE_OK, "sim init");
    AC_CHECK(autocore_sim_load_scenario(&sim, "hard_brake_ice"), "load hard_brake_ice");

    bool saw_abs_active = false;
    for (uint32_t i = 0U; i < 150U; ++i) {
        autocore_sim_step_10ms(&sim);
        if (sim.abs.abs_active) {
            saw_abs_active = true;
        }
    }
    AC_CHECK(saw_abs_active, "ABS activated during hard braking on ice");

    /* Wheel sensor fault -> SNA + warning lamp + DTC + DEGRADED */
    sim.ctrl.active_fault = AUTOCORE_FAULT_ABS_WHEEL_FL;
    autocore_sim_run_ms(&sim, 200U);
    AC_CHECK(sim.abs.abs_warning_lamp, "ABS warning lamp set on FL sensor fault");
    AC_CHECK(sim.abs.health == AUTOCORE_HEALTH_DEGRADED, "ABS degraded on sensor fault");
    AC_CHECK(autocore_dtc_is_active(&sim.abs.dtcs, ECU_ABS_DTC_WHEEL_FL), "ABS FL DTC latched");
    AC_CHECK((sim.dash.warning_lamp_mask & ECU_DASH_LAMP_ABS) != 0U, "Dashboard ABS lamp ON");
}

static void test_engine_overheat_misfire_and_sensor_fault(void) {
    static autocore_sim_t sim;
    AC_CHECK(autocore_sim_init(&sim) == AUTOCORE_OK, "sim init");
    AC_CHECK(autocore_sim_load_scenario(&sim, "engine_overheat"), "load engine_overheat");
    autocore_sim_run_ms(&sim, 1000U);

    AC_CHECK(sim.eng.engine_state == ECU_ENGINE_STATE_OVERHEAT, "Engine in OVERHEAT state");
    AC_CHECK(sim.eng.health == AUTOCORE_HEALTH_DEGRADED, "Engine DEGRADED on overheat");
    AC_CHECK(autocore_dtc_is_active(&sim.eng.dtcs, ECU_ENGINE_DTC_OVERHEAT), "Overheat DTC 0x0217");
    AC_CHECK((sim.dash.warning_lamp_mask & ECU_DASH_LAMP_MIL) != 0U, "Dashboard MIL lamp ON");

    sim.ctrl.active_fault = AUTOCORE_FAULT_ENG_MISFIRE;
    autocore_sim_run_ms(&sim, 200U);
    AC_CHECK(sim.eng.engine_state == ECU_ENGINE_STATE_FAULT, "Engine FAULT on misfire");
    AC_CHECK(sim.eng.health == AUTOCORE_HEALTH_FAULT, "Engine health FAULT on misfire");
    AC_CHECK(autocore_dtc_is_active(&sim.eng.dtcs, ECU_ENGINE_DTC_MISFIRE), "Misfire DTC 0x0300");

    sim.ctrl.active_fault = AUTOCORE_FAULT_ENG_SENSOR;
    autocore_sim_run_ms(&sim, 200U);
    AC_CHECK(autocore_dtc_is_active(&sim.eng.dtcs, ECU_ENGINE_DTC_SENSOR), "Sensor DTC 0x0100");
}

static void test_comm_loss_limp_home_and_stale_speed(void) {
    static autocore_sim_t sim;
    AC_CHECK(autocore_sim_init(&sim) == AUTOCORE_OK, "sim init");
    AC_CHECK(autocore_sim_load_scenario(&sim, "ecu_comm_loss"), "load ecu_comm_loss");
    autocore_sim_run_ms(&sim, 600U);

    AC_CHECK(sim.tcu.active_mode == AUTOCORE_SHIFT_MODE_LIMP_HOME, "TCU entered LIMP_HOME");
    AC_CHECK(sim.tcu.tcu_degraded, "TCU marked degraded");
    AC_CHECK((sim.dash.comm_timeout_mask & ECU_DASH_TMO_ENGINE) != 0U, "Dash detects ENG timeout");
    AC_CHECK((sim.dash.warning_lamp_mask & ECU_DASH_LAMP_COMM_TIMEOUT) != 0U, "Dash comm timeout lamp");

    /* Verify ABS offline causes displayed_speed = SNA */
    AC_CHECK(autocore_sim_init(&sim) == AUTOCORE_OK, "sim re-init");
    autocore_sim_run_ms(&sim, 300U);
    sim.ctrl.active_fault = AUTOCORE_FAULT_ABS_OFFLINE;
    autocore_sim_run_ms(&sim, 300U);
    AC_CHECK((sim.dash.comm_timeout_mask & ECU_DASH_TMO_ABS) != 0U, "Dash detects ABS timeout");
    AC_CHECK(sim.dash.displayed_speed_x100 == AUTOCORE_SNA_U16, "Stale speed reports SNA");
}

static void test_tcu_manual_downshift_protection(void) {
    static autocore_sim_t sim;
    AC_CHECK(autocore_sim_init(&sim) == AUTOCORE_OK, "sim init");
    sim.ctrl.driver.throttle_pct = 95.0f;
    autocore_sim_run_ms(&sim, 9000U); /* build speed > 65 km/h */

    sim.ctrl.driver.shift_mode = AUTOCORE_SHIFT_MODE_M;
    sim.ctrl.driver.manual_gear = AUTOCORE_GEAR_1;
    autocore_sim_run_ms(&sim, 200U);
    AC_CHECK(sim.tcu.shift_rejected, "TCU rejected over-rev downshift to 1st");
    AC_CHECK(autocore_dtc_is_active(&sim.tcu.dtcs, ECU_TCU_DTC_SHIFT_REJ), "TCU DTC 0x0730 set");
}

static void test_gateway_allowlist_and_rate_limit(void) {
    autocore_inmem_bus_t pt, ch;
    autocore_inmem_bus_init(&pt);
    autocore_inmem_bus_init(&ch);

    autocore_can_iface_t gw_pt, gw_ch, tx_pt, rx_ch, tx_ch, rx_pt;
    AC_CHECK(autocore_inmem_attach(&pt, AUTOCORE_ECU_GATEWAY, AUTOCORE_BUS_POWERTRAIN, false, false, &gw_pt) == AUTOCORE_OK, "gw pt");
    AC_CHECK(autocore_inmem_attach(&ch, AUTOCORE_ECU_GATEWAY, AUTOCORE_BUS_CHASSIS, false, false, &gw_ch) == AUTOCORE_OK, "gw ch");
    AC_CHECK(autocore_inmem_attach(&pt, AUTOCORE_ECU_ENGINE, AUTOCORE_BUS_POWERTRAIN, false, false, &tx_pt) == AUTOCORE_OK, "tx pt");
    AC_CHECK(autocore_inmem_attach(&ch, AUTOCORE_ECU_DASHBOARD, AUTOCORE_BUS_CHASSIS, false, false, &rx_ch) == AUTOCORE_OK, "rx ch");
    AC_CHECK(autocore_inmem_attach(&ch, AUTOCORE_ECU_ABS, AUTOCORE_BUS_CHASSIS, false, false, &tx_ch) == AUTOCORE_OK, "tx ch");
    AC_CHECK(autocore_inmem_attach(&pt, AUTOCORE_ECU_TCU, AUTOCORE_BUS_POWERTRAIN, false, false, &rx_pt) == AUTOCORE_OK, "rx pt");

    ecu_gateway_t gw;
    AC_CHECK(ecu_gateway_init(&gw, &gw_pt, &gw_ch, 0ULL) == AUTOCORE_OK, "gw init");
    AC_CHECK(ecu_gateway_default_route_count() == 13U, "13 allowlisted routes");

    /* Blocklisted / unauthorized IDs must be dropped */
    autocore_can_frame_t f_block = { .can_id = 0x400U, .dlc = 8U };
    autocore_can_frame_t f_unk   = { .can_id = 0x666U, .dlc = 8U };
    AC_CHECK(autocore_can_send(&tx_ch, &f_block) == AUTOCORE_OK, "send 0x400");
    AC_CHECK(autocore_can_send(&tx_pt, &f_unk) == AUTOCORE_OK, "send 0x666");
    (void)autocore_inmem_dispatch_all(&pt, 32U);
    (void)autocore_inmem_dispatch_all(&ch, 32U);
    (void)ecu_gateway_step(&gw, 10000ULL);
    AC_CHECK(gw.dropped_policy == 2U, "GW dropped 0x400 and 0x666 by policy");

    /* Rate-limit flood on 0x100 (max 30 Hz, burst cap 3 frames) */
    for (int i = 0; i < 15; ++i) {
        autocore_can_frame_t f100 = { .can_id = 0x100U, .dlc = 8U };
        (void)autocore_can_send(&tx_pt, &f100);
    }
    (void)autocore_inmem_dispatch_all(&pt, 64U);
    (void)ecu_gateway_step(&gw, 15000ULL);
    AC_CHECK(gw.dropped_rate_limit > 0U, "GW rate limiter dropped excess 0x100 frames");
    AC_CHECK(gw.forwarded_pt_to_ch <= 4U, "GW capped burst of 0x100");
    (void)rx_ch;
    (void)rx_pt;
}

static void test_security_listen_only_enforcement(void) {
    autocore_inmem_bus_t pt, ch;
    autocore_inmem_bus_init(&pt);
    autocore_inmem_bus_init(&ch);
    autocore_can_iface_t bad_pt, ok_ch;
    AC_CHECK(autocore_inmem_attach(&pt, AUTOCORE_ECU_SECURITY, AUTOCORE_BUS_POWERTRAIN, false, false, &bad_pt) == AUTOCORE_OK, "attach");
    AC_CHECK(autocore_inmem_attach(&ch, AUTOCORE_ECU_SECURITY, AUTOCORE_BUS_CHASSIS, true, false, &ok_ch) == AUTOCORE_OK, "attach");

    ecu_security_t sec;
    AC_CHECK(ecu_security_init(&sec, &bad_pt, &ok_ch, NULL, 0ULL) == AUTOCORE_ERR_PERMISSION,
             "ECU_SECURITY rejects non-listen-only tap");
}

static bool has_event_category(ecu_security_t *sec, autocore_sec_category_t cat, bool require_confirmed) {
    autocore_sec_event_t ev;
    while (ecu_security_pop_event(sec, &ev) == AUTOCORE_OK) {
        if ((ev.category == cat) && (!require_confirmed || ev.confirmed)) {
            return true;
        }
    }
    return false;
}

static void test_security_ids_all_attack_scenarios(void) {
    struct {
        const char *scenario;
        autocore_sec_category_t expected_cat;
        bool require_confirmed;
    } cases[] = {
        { "flood_attack",      AUTOCORE_SEC_CAT_FLOOD,     true  },
        { "replay_attack",     AUTOCORE_SEC_CAT_REPLAY,    true  },
        { "spoof_attack",      AUTOCORE_SEC_CAT_SPOOF,     true  },
        { "wrong_bus_attack",  AUTOCORE_SEC_CAT_UNAUTH_ID, true  },
        { "unknown_id_attack", AUTOCORE_SEC_CAT_UNAUTH_ID, true  },
        { "anomaly_attack",    AUTOCORE_SEC_CAT_ANOMALY,   false }
    };

    static autocore_sim_t sim;
    for (size_t i = 0U; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        AC_CHECK(autocore_sim_init(&sim) == AUTOCORE_OK, "sim init");
        AC_CHECK(autocore_sim_load_scenario(&sim, cases[i].scenario), "load attack scenario");
        autocore_sim_run_ms(&sim, 600U);
        const bool found = has_event_category(&sim.sec, cases[i].expected_cat, cases[i].require_confirmed);
        AC_CHECK(found, cases[i].scenario);
    }

    /* Comm-loss detection test */
    AC_CHECK(autocore_sim_init(&sim) == AUTOCORE_OK, "sim init for comm loss");
    AC_CHECK(autocore_sim_load_scenario(&sim, "ecu_comm_loss"), "load ecu_comm_loss");
    autocore_sim_run_ms(&sim, 600U);
    AC_CHECK(has_event_category(&sim.sec, AUTOCORE_SEC_CAT_COMM_LOSS, false), "IDS detects COMM_LOSS");
}

static void test_uds_light_cross_gateway_and_local(void) {
    static autocore_sim_t sim;
    AC_CHECK(autocore_sim_init(&sim) == AUTOCORE_OK, "sim init");
    AC_CHECK(autocore_sim_load_scenario(&sim, "engine_overheat"), "load overheat for DTC");
    autocore_sim_run_ms(&sim, 400U);

    /* ReadDTCByStatusMask (0x19 0x02 0x09) sent from Chassis tester -> GW -> ECU_ENGINE -> 0x7E8 -> GW -> Tester */
    const uint8_t read_dtc[3] = { 0x19U, 0x02U, 0x09U };
    AC_CHECK(autocore_sim_send_uds(&sim, 0x7E0U, read_dtc, 3U) == AUTOCORE_OK, "send UDS 0x19");
    autocore_sim_run_ms(&sim, 50U);
    AC_CHECK(sim.last_uds_resp_id == 0x7E8U, "UDS resp from ECU_ENGINE 0x7E8");
    AC_CHECK(sim.last_uds_resp_len == 6U, "UDS 0x59 SF len=6");
    AC_CHECK(sim.last_uds_resp[0] == 0x59U, "positive resp 0x59");
    AC_CHECK(sim.last_uds_resp[2] >= 1U, "at least 1 active DTC reported");
    AC_CHECK(sim.last_uds_resp[3] == 0x02U && sim.last_uds_resp[4] == 0x17U, "reports DTC 0x0217");

    /* ClearDTC (0x14 FF FF FF) */
    const uint8_t clear_dtc[4] = { 0x14U, 0xFFU, 0xFFU, 0xFFU };
    sim.ctrl.active_fault = AUTOCORE_FAULT_NONE;
    sim.plant.coolant_temp_c = 80.0f;
    sim.eng.overheat_latched = false;
    AC_CHECK(autocore_sim_send_uds(&sim, 0x7E0U, clear_dtc, 4U) == AUTOCORE_OK, "send UDS 0x14");
    autocore_sim_run_ms(&sim, 50U);
    AC_CHECK(sim.last_uds_resp_id == 0x7E8U && sim.last_uds_resp[0] == 0x54U, "positive resp 0x54");
    AC_CHECK(autocore_dtc_count(&sim.eng.dtcs, AUTOCORE_DTC_STATUS_ACTIVE_MASK) == 0U, "DTCs cleared");

    /* ECUReset soft (0x11 0x03) on Engine */
    const uint8_t reset_req[2] = { 0x11U, 0x03U };
    AC_CHECK(autocore_sim_send_uds(&sim, 0x7E0U, reset_req, 2U) == AUTOCORE_OK, "send UDS 0x11 0x03");
    autocore_sim_run_ms(&sim, 50U);
    AC_CHECK(sim.last_uds_resp_id == 0x7E8U && sim.last_uds_resp[0] == 0x51U && sim.last_uds_resp[1] == 0x03U,
             "positive resp 0x51 0x03");
    AC_CHECK(sim.eng.reset_reason == AUTOCORE_RESET_REASON_DIAG_REQ, "reset_reason == DIAG_REQ");

    /* Unsupported service -> NRC 0x11 */
    const uint8_t bad_sid[1] = { 0x3EU };
    AC_CHECK(autocore_sim_send_uds(&sim, 0x7E2U, bad_sid, 1U) == AUTOCORE_OK, "send unsupported SID to ABS");
    autocore_sim_run_ms(&sim, 50U);
    AC_CHECK(sim.last_uds_resp_id == 0x7EAU && sim.last_uds_resp[0] == 0x7FU && sim.last_uds_resp[2] == 0x11U,
             "NRC 0x11 returned by ABS");
}

static void test_benchmark_and_stress_60s_sim(void) {
    static autocore_sim_t sim;
    AC_CHECK(autocore_sim_init(&sim) == AUTOCORE_OK, "sim init");
    sim.ctrl.driver.throttle_pct = 55.0f;

    const double t0 = monotonic_ms();
    autocore_sim_run_ms(&sim, 60000U); /* 60 simulated seconds = 6000 ticks */
    const double elapsed_ms = monotonic_ms() - t0;

    autocore_telemetry_t t;
    autocore_sim_get_telemetry(&sim, &t);

    const uint64_t total_frames = t.bus_pt_dispatched + t.bus_ch_dispatched;
    const double speedup = 60000.0 / ((elapsed_ms > 0.001) ? elapsed_ms : 0.001);
    const double fps = ((double)total_frames * 1000.0) / ((elapsed_ms > 0.001) ? elapsed_ms : 0.001);

    printf("  [BENCH] 60s sim (6000 ticks) completed in %.2f ms (%.1fx realtime)\n", elapsed_ms, speedup);
    printf("  [BENCH] Dispatched frames: PT=%llu, CH=%llu, Total=%llu (%.0f frames/s)\n",
           (unsigned long long)t.bus_pt_dispatched,
           (unsigned long long)t.bus_ch_dispatched,
           (unsigned long long)total_frames,
           fps);
    printf("  [BENCH] Gateway fwd: PT->CH=%u, CH->PT=%u | IDS inspected=%u, false_confirmed=%u\n",
           (unsigned int)t.gw_fwd_pt_ch,
           (unsigned int)t.gw_fwd_ch_pt,
           (unsigned int)t.sec_frames_inspected,
           (unsigned int)t.sec_confirmed_attacks);

    AC_CHECK(t.sec_confirmed_attacks == 0U, "zero false confirmed attacks over 60s stress run");
    AC_CHECK(t.gw_drop_policy == 840U, "policy drops == exact 840 local-only CH frames over 60s");
    AC_CHECK(t.gw_drop_rate == 0U, "zero unexpected rate drops over 60s");
    AC_CHECK(t.comm_timeout_mask == 0U, "zero comm timeouts over 60s");
    AC_CHECK(sim.bus_pt.tx_drop_count == 0ULL && sim.bus_ch.tx_drop_count == 0ULL, "zero bus TX drops");
}

int main(void) {
    printf("=== AutoCore Integration & Security Test Suite ===\n");
    RUN_TEST(test_normal_drive_and_gateway_routing);
    RUN_TEST(test_pause_freezes_clock_no_false_timeout);
    RUN_TEST(test_abs_ice_braking_and_wheel_sensor_fault);
    RUN_TEST(test_engine_overheat_misfire_and_sensor_fault);
    RUN_TEST(test_comm_loss_limp_home_and_stale_speed);
    RUN_TEST(test_tcu_manual_downshift_protection);
    RUN_TEST(test_gateway_allowlist_and_rate_limit);
    RUN_TEST(test_security_listen_only_enforcement);
    RUN_TEST(test_security_ids_all_attack_scenarios);
    RUN_TEST(test_uds_light_cross_gateway_and_local);
    RUN_TEST(test_benchmark_and_stress_60s_sim);
    printf("=== Summary: %d/%d passed ===\n", g_tests_run - g_tests_failed, g_tests_run);
    return (g_tests_failed == 0) ? 0 : 1;
}
