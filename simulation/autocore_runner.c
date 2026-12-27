#define _POSIX_C_SOURCE 200809L

#include "autocore_sim_engine.h"

#ifdef AUTOCORE_WITH_SOCKETCAN
#include "autocore_can_socketcan.h"
#endif

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop = 0;

static void handle_sig(int sig) {
    (void)sig;
    g_stop = 1;
}

static int format_telemetry_json(const autocore_sim_t *sim, char *buf, size_t cap) {
    autocore_telemetry_t t;
    autocore_sim_get_telemetry(sim, &t);

    char uds_hex[32];
    size_t upos = 0U;
    uds_hex[0] = '\0';
    for (uint8_t i = 0U; (i < t.last_uds_resp_len) && (i < 7U); ++i) {
        const int w = snprintf(&uds_hex[upos], sizeof(uds_hex) - upos,
                               (i == 0U) ? "%02X" : " %02X",
                               (unsigned int)t.last_uds_resp[i]);
        if ((w > 0) && ((size_t)w < (sizeof(uds_hex) - upos))) {
            upos += (size_t)w;
        }
    }

    return snprintf(
        buf, cap,
        "{\"ok\":true,\"sim_time_ms\":%.1f,\"paused\":%s,\"speed_multiplier\":%.2f,"
        "\"vehicle_speed_kmh\":%.2f,\"engine_rpm\":%.1f,\"throttle_pct\":%.1f,"
        "\"brake_pct\":%.1f,\"road_friction_mu\":%.2f,\"engine_load_pct\":%.1f,"
        "\"coolant_temp_c\":%.1f,\"oil_temp_c\":%.1f,\"fuel_rate_lh\":%.2f,"
        "\"brake_pressure_bar\":%.1f,"
        "\"wheel_speed_kmh\":[%.1f,%.1f,%.1f,%.1f],"
        "\"actual_gear\":%u,\"target_gear\":%u,\"shift_mode\":%u,\"engine_state\":%u,"
        "\"abs_active\":%s,\"abs_warning_lamp\":%s,\"shift_in_progress\":%s,"
        "\"tcu_degraded\":%s,\"warning_lamp_mask\":%u,\"comm_timeout_mask\":%u,"
        "\"total_dtcs\":%u,"
        "\"ecu_health\":[\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"],"
        "\"ecu_dtc_count\":[%u,%u,%u,%u,%u,%u],"
        "\"gateway\":{\"fwd_pt_ch\":%u,\"fwd_ch_pt\":%u,\"drop_policy\":%u,"
        "\"drop_rate\":%u,\"drop_malformed\":%u},"
        "\"buses\":{\"pt_dispatched\":%llu,\"ch_dispatched\":%llu},"
        "\"security\":{\"frames_inspected\":%u,\"total_events\":%u,"
        "\"confirmed_attacks\":%u,\"max_severity\":\"%s\",\"last_category\":\"%s\","
        "\"last_offending_id\":\"0x%03X\"},"
        "\"active_fault\":\"%s\",\"active_attack\":\"%s\","
        "\"last_uds\":{\"resp_id\":\"0x%03X\",\"len\":%u,\"hex\":\"%s\"}}\n",
        (double)t.sim_time_us / 1000.0,
        t.paused ? "true" : "false",
        (double)t.speed_multiplier,
        (double)t.vehicle_speed_kmh,
        (double)t.engine_rpm,
        (double)t.throttle_pct,
        (double)sim->ctrl.driver.brake_pct,
        (double)sim->ctrl.driver.road_friction_mu,
        (double)t.engine_load_pct,
        (double)t.coolant_temp_c,
        (double)t.oil_temp_c,
        (double)t.fuel_rate_lh,
        (double)t.brake_pressure_bar,
        (double)t.wheel_speed_kmh[0], (double)t.wheel_speed_kmh[1],
        (double)t.wheel_speed_kmh[2], (double)t.wheel_speed_kmh[3],
        (unsigned int)t.actual_gear, (unsigned int)t.target_gear,
        (unsigned int)t.shift_mode, (unsigned int)t.engine_state,
        t.abs_active ? "true" : "false",
        t.abs_warning_lamp ? "true" : "false",
        t.shift_in_progress ? "true" : "false",
        t.tcu_degraded ? "true" : "false",
        (unsigned int)t.warning_lamp_mask,
        (unsigned int)t.comm_timeout_mask,
        (unsigned int)t.total_dtcs,
        autocore_health_name((autocore_health_t)t.ecu_health[0]),
        autocore_health_name((autocore_health_t)t.ecu_health[1]),
        autocore_health_name((autocore_health_t)t.ecu_health[2]),
        autocore_health_name((autocore_health_t)t.ecu_health[3]),
        autocore_health_name((autocore_health_t)t.ecu_health[4]),
        autocore_health_name((autocore_health_t)t.ecu_health[5]),
        (unsigned int)t.ecu_dtc_count[0], (unsigned int)t.ecu_dtc_count[1],
        (unsigned int)t.ecu_dtc_count[2], (unsigned int)t.ecu_dtc_count[3],
        (unsigned int)t.ecu_dtc_count[4], (unsigned int)t.ecu_dtc_count[5],
        (unsigned int)t.gw_fwd_pt_ch, (unsigned int)t.gw_fwd_ch_pt,
        (unsigned int)t.gw_drop_policy, (unsigned int)t.gw_drop_rate,
        (unsigned int)t.gw_drop_malformed,
        (unsigned long long)t.bus_pt_dispatched,
        (unsigned long long)t.bus_ch_dispatched,
        (unsigned int)t.sec_frames_inspected,
        (unsigned int)t.sec_total_events,
        (unsigned int)t.sec_confirmed_attacks,
        autocore_sec_sev_name((autocore_sec_severity_t)t.sec_max_severity),
        autocore_sec_cat_name((autocore_sec_category_t)t.sec_last_category),
        (unsigned int)t.sec_last_offending_id,
        autocore_fault_name((autocore_fault_type_t)t.active_fault),
        autocore_attack_name((autocore_attack_type_t)t.active_attack),
        (unsigned int)t.last_uds_resp_id,
        (unsigned int)t.last_uds_resp_len,
        uds_hex);
}

static void print_telemetry_human(FILE *out, const autocore_sim_t *sim, const char *scenario) {
    autocore_telemetry_t t;
    autocore_sim_get_telemetry(sim, &t);
    fprintf(out, "=== AutoCore Simulation Result (%s) ===\n", scenario);
    fprintf(out, "sim_time_ms=%.1f  speed=%.2f km/h  rpm=%.1f  gear=%u  brake=%.1f bar  abs=%s\n",
            (double)t.sim_time_us / 1000.0,
            (double)t.vehicle_speed_kmh,
            (double)t.engine_rpm,
            (unsigned int)t.actual_gear,
            (double)t.brake_pressure_bar,
            t.abs_active ? "ACTIVE" : "off");
    fprintf(out, "coolant=%.1f C  lamps=0x%02X  tmo=0x%02X  total_dtcs=%u\n",
            (double)t.coolant_temp_c,
            (unsigned int)t.warning_lamp_mask,
            (unsigned int)t.comm_timeout_mask,
            (unsigned int)t.total_dtcs);
    fprintf(out, "health: ENG=%s TCU=%s ABS=%s DASH=%s GW=%s SEC=%s\n",
            autocore_health_name((autocore_health_t)t.ecu_health[0]),
            autocore_health_name((autocore_health_t)t.ecu_health[1]),
            autocore_health_name((autocore_health_t)t.ecu_health[2]),
            autocore_health_name((autocore_health_t)t.ecu_health[3]),
            autocore_health_name((autocore_health_t)t.ecu_health[4]),
            autocore_health_name((autocore_health_t)t.ecu_health[5]));
    fprintf(out, "gateway: fwd_pt_ch=%u fwd_ch_pt=%u drop_policy=%u drop_rate=%u drop_malformed=%u\n",
            (unsigned int)t.gw_fwd_pt_ch, (unsigned int)t.gw_fwd_ch_pt,
            (unsigned int)t.gw_drop_policy, (unsigned int)t.gw_drop_rate,
            (unsigned int)t.gw_drop_malformed);
    fprintf(out, "security: inspected=%u events=%u confirmed=%u max_sev=%s last_cat=%s id=0x%03X\n",
            (unsigned int)t.sec_frames_inspected,
            (unsigned int)t.sec_total_events,
            (unsigned int)t.sec_confirmed_attacks,
            autocore_sec_sev_name((autocore_sec_severity_t)t.sec_max_severity),
            autocore_sec_cat_name((autocore_sec_category_t)t.sec_last_category),
            (unsigned int)t.sec_last_offending_id);
}

static bool write_all(int fd, const char *buf, size_t len) {
    size_t sent = 0U;
    while (sent < len) {
        const ssize_t n = write(fd, buf + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        sent += (size_t)n;
    }
    return true;
}

static bool json_get_str(const char *json, const char *key, char *out, size_t cap) {
    char pat[64];
    const int pn = snprintf(pat, sizeof(pat), "\"%s\"", key);
    if ((pn <= 0) || ((size_t)pn >= sizeof(pat))) {
        return false;
    }
    const char *p = strstr(json, pat);
    if (p == NULL) {
        return false;
    }
    p += (size_t)pn;
    while (*p == ' ' || *p == '\t' || *p == ':') {
        p++;
    }
    if (*p != '"') {
        return false;
    }
    p++;
    size_t i = 0U;
    while ((*p != '\0') && (*p != '"') && (i + 1U < cap)) {
        out[i++] = *p++;
    }
    out[i] = '\0';
    return (*p == '"');
}

static bool json_get_double(const char *json, const char *key, double *out) {
    char pat[64];
    const int pn = snprintf(pat, sizeof(pat), "\"%s\"", key);
    if ((pn <= 0) || ((size_t)pn >= sizeof(pat))) {
        return false;
    }
    const char *p = strstr(json, pat);
    if (p == NULL) {
        return false;
    }
    p += (size_t)pn;
    while (*p == ' ' || *p == '\t' || *p == ':') {
        p++;
    }
    char *endptr = NULL;
    const double val = strtod(p, &endptr);
    if (endptr == p) {
        return false;
    }
    *out = val;
    return true;
}

static bool json_get_bool(const char *json, const char *key, bool *out) {
    char pat[64];
    const int pn = snprintf(pat, sizeof(pat), "\"%s\"", key);
    if ((pn <= 0) || ((size_t)pn >= sizeof(pat))) {
        return false;
    }
    const char *p = strstr(json, pat);
    if (p == NULL) {
        return false;
    }
    p += (size_t)pn;
    while (*p == ' ' || *p == '\t' || *p == ':') {
        p++;
    }
    if (strncmp(p, "true", 4U) == 0) {
        *out = true;
        return true;
    }
    if (strncmp(p, "false", 5U) == 0) {
        *out = false;
        return true;
    }
    return false;
}

static autocore_fault_type_t parse_fault(const char *s) {
    if (strcmp(s, "overheat") == 0)       { return AUTOCORE_FAULT_OVERHEAT; }
    if (strcmp(s, "engine_sensor") == 0)  { return AUTOCORE_FAULT_ENG_SENSOR; }
    if (strcmp(s, "engine_misfire") == 0) { return AUTOCORE_FAULT_ENG_MISFIRE; }
    if (strcmp(s, "abs_wheel_fl") == 0)   { return AUTOCORE_FAULT_ABS_WHEEL_FL; }
    if (strcmp(s, "tcu_limp") == 0)       { return AUTOCORE_FAULT_TCU_LIMP; }
    if (strcmp(s, "engine_offline") == 0) { return AUTOCORE_FAULT_ENG_OFFLINE; }
    if (strcmp(s, "abs_offline") == 0)    { return AUTOCORE_FAULT_ABS_OFFLINE; }
    return AUTOCORE_FAULT_NONE;
}

static autocore_attack_type_t parse_attack(const char *s) {
    if (strcmp(s, "flood_pt") == 0)    { return AUTOCORE_ATTACK_FLOOD_PT; }
    if (strcmp(s, "replay") == 0)      { return AUTOCORE_ATTACK_REPLAY; }
    if (strcmp(s, "spoof_crc") == 0)   { return AUTOCORE_ATTACK_SPOOF_CRC; }
    if (strcmp(s, "wrong_bus") == 0)   { return AUTOCORE_ATTACK_WRONG_BUS; }
    if (strcmp(s, "unknown_id") == 0)  { return AUTOCORE_ATTACK_UNKNOWN_ID; }
    if (strcmp(s, "anomaly_rpm") == 0) { return AUTOCORE_ATTACK_ANOMALY; }
    return AUTOCORE_ATTACK_NONE;
}

static int format_events_json(autocore_sim_t *sim, uint32_t max_ev, char *buf, size_t cap) {
    size_t pos = 0U;
    int w = snprintf(buf + pos, cap - pos, "{\"ok\":true,\"events\":[");
    if ((w <= 0) || ((size_t)w >= cap - pos)) { return -1; }
    pos += (size_t)w;

    uint32_t emitted = 0U;
    autocore_sec_event_t ev;
    while ((emitted < max_ev) && (ecu_security_pop_event(&sim->sec, &ev) == AUTOCORE_OK)) {
        if (emitted > 0U) {
            if (pos + 2U >= cap) { break; }
            buf[pos++] = ',';
        }
        w = snprintf(
            buf + pos, cap - pos,
            "{\"ts_ms\":%.1f,\"severity\":\"%s\",\"category\":\"%s\","
            "\"bus_id\":%u,\"can_id\":\"0x%03X\",\"detail_code\":%u,"
            "\"confirmed\":%s,\"observed\":%u,\"expected\":%u,\"message\":\"",
            (double)ev.timestamp_us / 1000.0,
            autocore_sec_sev_name(ev.severity),
            autocore_sec_cat_name(ev.category),
            (unsigned int)ev.bus_id,
            (unsigned int)ev.can_id,
            (unsigned int)ev.detail_code,
            ev.confirmed ? "true" : "false",
            (unsigned int)ev.observed_value,
            (unsigned int)ev.expected_value);
        if ((w <= 0) || ((size_t)w >= cap - pos)) { break; }
        pos += (size_t)w;
        for (const char *p = ev.message; (*p != '\0') && (pos + 8U < cap); ++p) {
            if (*p == '"' || *p == '\\') {
                buf[pos++] = '\\';
            }
            buf[pos++] = ((unsigned char)*p < 0x20U) ? ' ' : *p;
        }
        w = snprintf(buf + pos, cap - pos, "\"}");
        if ((w <= 0) || ((size_t)w >= cap - pos)) { break; }
        pos += (size_t)w;
        emitted++;
    }
    w = snprintf(buf + pos, cap - pos, "]}\n");
    if ((w <= 0) || ((size_t)w >= cap - pos)) { return -1; }
    pos += (size_t)w;
    return (int)pos;
}

static bool handle_ipc_command(autocore_sim_t *sim,
                               const char *line,
                               int client_fd,
                               bool *should_quit) {
    char cmd[48];
    char resp[8192];
    if (!json_get_str(line, "cmd", cmd, sizeof(cmd))) {
        const char *err = "{\"ok\":false,\"error\":\"missing cmd\"}\n";
        return write_all(client_fd, err, strlen(err));
    }

    if (strcmp(cmd, "get_telemetry") == 0) {
        const int n = format_telemetry_json(sim, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "pop_events") == 0) {
        double max_d = 32.0;
        (void)json_get_double(line, "max", &max_d);
        uint32_t max_ev = (max_d < 1.0) ? 1U : ((max_d > 64.0) ? 64U : (uint32_t)max_d);
        const int n = format_events_json(sim, max_ev, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "step") == 0) {
        double ms_d = 10.0;
        (void)json_get_double(line, "ms", &ms_d);
        if (ms_d < 10.0) { ms_d = 10.0; }
        if (ms_d > 10000.0) { ms_d = 10000.0; }
        autocore_sim_run_ms(sim, (uint32_t)ms_d);
        const int n = format_telemetry_json(sim, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "pause") == 0) {
        sim->ctrl.paused = true;
        const int n = format_telemetry_json(sim, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "resume") == 0) {
        sim->ctrl.paused = false;
        const int n = format_telemetry_json(sim, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "reset") == 0) {
        autocore_sim_reset(sim);
        const int n = format_telemetry_json(sim, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "set_speed") == 0) {
        double mult = 1.0;
        if (json_get_double(line, "multiplier", &mult)) {
            if (mult < 0.25) { mult = 0.25; }
            if (mult > 4.0) { mult = 4.0; }
            sim->ctrl.speed_multiplier = (float)mult;
        }
        const int n = format_telemetry_json(sim, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "set_driver") == 0) {
        double v = 0.0;
        bool b = false;
        if (json_get_bool(line, "ignition_on", &b)) {
            sim->ctrl.driver.ignition_on = b;
        }
        if (json_get_double(line, "throttle_pct", &v)) {
            if (v < 0.0) { v = 0.0; }
            if (v > 100.0) { v = 100.0; }
            sim->ctrl.driver.throttle_pct = (float)v;
        }
        if (json_get_double(line, "brake_pct", &v)) {
            if (v < 0.0) { v = 0.0; }
            if (v > 100.0) { v = 100.0; }
            sim->ctrl.driver.brake_pct = (float)v;
        }
        if (json_get_double(line, "road_friction_mu", &v)) {
            if (v < 0.15) { v = 0.15; }
            if (v > 1.0) { v = 1.0; }
            sim->ctrl.driver.road_friction_mu = (float)v;
        }
        if (json_get_double(line, "shift_mode", &v)) {
            if ((v >= 0.0) && (v <= 5.0)) {
                sim->ctrl.driver.shift_mode = (autocore_shift_mode_t)((uint32_t)v);
            }
        }
        if (json_get_double(line, "manual_gear", &v)) {
            if ((v >= 0.0) && (v <= 8.0)) {
                sim->ctrl.driver.manual_gear = (autocore_gear_t)((uint32_t)v);
            }
        }
        const int n = format_telemetry_json(sim, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "inject_fault") == 0) {
        char fname[48];
        if (json_get_str(line, "fault", fname, sizeof(fname))) {
            sim->ctrl.active_fault = parse_fault(fname);
        }
        const int n = format_telemetry_json(sim, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "inject_attack") == 0) {
        char aname[48];
        double ticks_d = 15.0;
        (void)json_get_double(line, "ticks", &ticks_d);
        if (json_get_str(line, "attack", aname, sizeof(aname))) {
            const autocore_attack_type_t a = parse_attack(aname);
            sim->ctrl.active_attack = a;
            sim->ctrl.attack_ticks_left = (a == AUTOCORE_ATTACK_NONE)
                                              ? 0U
                                              : ((ticks_d < 1.0) ? 1U : ((ticks_d > 500.0) ? 500U : (uint32_t)ticks_d));
        }
        const int n = format_telemetry_json(sim, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "load_scenario") == 0) {
        char sname[64];
        if (!json_get_str(line, "name", sname, sizeof(sname)) ||
            !autocore_sim_load_scenario(sim, sname)) {
            const char *err = "{\"ok\":false,\"error\":\"unknown scenario\"}\n";
            return write_all(client_fd, err, strlen(err));
        }
        const int n = format_telemetry_json(sim, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "uds") == 0) {
        double req_id_d = 2016.0;
        double sid_d = 25.0;
        double sub_d = 2.0;
        double mask_d = 9.0;
        (void)json_get_double(line, "req_id", &req_id_d);
        (void)json_get_double(line, "sid", &sid_d);
        const uint16_t req_id = (uint16_t)req_id_d;
        const uint8_t sid = (uint8_t)sid_d;
        uint8_t payload[7];
        uint8_t len = 0U;
        if (sid == AUTOCORE_UDS_SID_ECU_RESET) {
            (void)json_get_double(line, "sub", &sub_d);
            payload[0] = sid;
            payload[1] = (uint8_t)sub_d;
            len = 2U;
        } else if (sid == AUTOCORE_UDS_SID_CLEAR_DTC) {
            payload[0] = sid;
            payload[1] = 0xFFU;
            payload[2] = 0xFFU;
            payload[3] = 0xFFU;
            len = 4U;
        } else if (sid == AUTOCORE_UDS_SID_READ_DTC) {
            (void)json_get_double(line, "sub", &sub_d);
            (void)json_get_double(line, "mask", &mask_d);
            payload[0] = sid;
            payload[1] = (uint8_t)sub_d;
            payload[2] = (uint8_t)mask_d;
            len = 3U;
        } else {
            payload[0] = sid;
            len = 1U;
        }
        const autocore_status_t st = autocore_sim_send_uds(sim, req_id, payload, len);
        if (st == AUTOCORE_OK) {
            autocore_sim_run_ms(sim, 40U);
        }
        const int n = format_telemetry_json(sim, resp, sizeof(resp));
        return (n > 0) && write_all(client_fd, resp, (size_t)n);
    }
    if (strcmp(cmd, "quit") == 0) {
        *should_quit = true;
        const char *ok = "{\"ok\":true,\"quitting\":true}\n";
        return write_all(client_fd, ok, strlen(ok));
    }

    const char *err = "{\"ok\":false,\"error\":\"unknown cmd\"}\n";
    return write_all(client_fd, err, strlen(err));
}

static int run_ipc_server(autocore_sim_t *sim, const char *sock_path, bool realtime) {
    (void)unlink(sock_path);
    const int srv = socket(AF_UNIX, SOCK_STREAM, 0);
    if (srv < 0) {
        perror("socket");
        return 1;
    }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    const int pn = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);
    if ((pn < 0) || ((size_t)pn >= sizeof(addr.sun_path))) {
        fprintf(stderr, "IPC socket path too long\n");
        (void)close(srv);
        return 1;
    }
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        (void)close(srv);
        return 1;
    }
    if (listen(srv, 4) < 0) {
        perror("listen");
        (void)close(srv);
        (void)unlink(sock_path);
        return 1;
    }

    fprintf(stdout, "AutoCore IPC listening on %s (realtime=%s)\n",
            sock_path, realtime ? "on" : "off");
    fflush(stdout);

    int client = -1;
    char inbuf[2048];
    size_t inlen = 0U;
    bool quit = false;

    while (!g_stop && !quit) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(srv, &rfds);
        int maxfd = srv;
        if (client >= 0) {
            FD_SET(client, &rfds);
            if (client > maxfd) {
                maxfd = client;
            }
        }
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = realtime ? 10000 : 50000;

        const int rc = select(maxfd + 1, &rfds, NULL, NULL, &tv);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("select");
            break;
        }

        if (realtime && !sim->ctrl.paused) {
            autocore_sim_step_10ms(sim);
        }

        if (FD_ISSET(srv, &rfds)) {
            const int cfd = accept(srv, NULL, NULL);
            if (cfd >= 0) {
                if (client >= 0) {
                    (void)close(client);
                }
                client = cfd;
                inlen = 0U;
            }
        }

        if ((client >= 0) && FD_ISSET(client, &rfds)) {
            const ssize_t n = read(client, inbuf + inlen, sizeof(inbuf) - 1U - inlen);
            if (n <= 0) {
                (void)close(client);
                client = -1;
                inlen = 0U;
                continue;
            }
            inlen += (size_t)n;
            inbuf[inlen] = '\0';

            char *nl = NULL;
            while ((nl = strchr(inbuf, '\n')) != NULL) {
                *nl = '\0';
                if (!handle_ipc_command(sim, inbuf, client, &quit)) {
                    (void)close(client);
                    client = -1;
                    inlen = 0U;
                    break;
                }
                const size_t consumed = (size_t)(nl - inbuf) + 1U;
                const size_t rem = inlen - consumed;
                if (rem > 0U) {
                    memmove(inbuf, nl + 1, rem);
                }
                inlen = rem;
                inbuf[inlen] = '\0';
                if (quit) {
                    break;
                }
            }
            if (inlen >= sizeof(inbuf) - 2U) {
                inlen = 0U;
            }
        }
    }

    if (client >= 0) {
        (void)close(client);
    }
    (void)close(srv);
    (void)unlink(sock_path);
    return 0;
}

#ifdef AUTOCORE_WITH_SOCKETCAN
static int run_socketcan_mode(const char *pt_if, const char *ch_if, uint32_t duration_ms) {
    static autocore_socketcan_ctx_t ctx_eng, ctx_tcu, ctx_abs, ctx_dash;
    static autocore_socketcan_ctx_t ctx_gw_pt, ctx_gw_ch;
    static autocore_socketcan_ctx_t ctx_sec_pt, ctx_sec_ch, ctx_sec_tx;
    static autocore_socketcan_ctx_t ctx_pl_pt, ctx_pl_ch;

    autocore_can_iface_t if_eng, if_tcu, if_abs, if_dash;
    autocore_can_iface_t if_gw_pt, if_gw_ch;
    autocore_can_iface_t if_sec_pt, if_sec_ch, if_sec_tx;
    autocore_can_iface_t if_pl_pt, if_pl_ch;

    if (autocore_socketcan_open(&ctx_eng, pt_if, AUTOCORE_BUS_POWERTRAIN, false, false, &if_eng) != AUTOCORE_OK ||
        autocore_socketcan_open(&ctx_tcu, pt_if, AUTOCORE_BUS_POWERTRAIN, false, false, &if_tcu) != AUTOCORE_OK ||
        autocore_socketcan_open(&ctx_abs, ch_if, AUTOCORE_BUS_CHASSIS, false, false, &if_abs) != AUTOCORE_OK ||
        autocore_socketcan_open(&ctx_dash, ch_if, AUTOCORE_BUS_CHASSIS, false, false, &if_dash) != AUTOCORE_OK ||
        autocore_socketcan_open(&ctx_gw_pt, pt_if, AUTOCORE_BUS_POWERTRAIN, false, false, &if_gw_pt) != AUTOCORE_OK ||
        autocore_socketcan_open(&ctx_gw_ch, ch_if, AUTOCORE_BUS_CHASSIS, false, false, &if_gw_ch) != AUTOCORE_OK ||
        autocore_socketcan_open(&ctx_sec_pt, pt_if, AUTOCORE_BUS_POWERTRAIN, true, true, &if_sec_pt) != AUTOCORE_OK ||
        autocore_socketcan_open(&ctx_sec_ch, ch_if, AUTOCORE_BUS_CHASSIS, true, true, &if_sec_ch) != AUTOCORE_OK ||
        autocore_socketcan_open(&ctx_sec_tx, ch_if, AUTOCORE_BUS_CHASSIS, false, false, &if_sec_tx) != AUTOCORE_OK ||
        autocore_socketcan_open(&ctx_pl_pt, pt_if, AUTOCORE_BUS_POWERTRAIN, true, true, &if_pl_pt) != AUTOCORE_OK ||
        autocore_socketcan_open(&ctx_pl_ch, ch_if, AUTOCORE_BUS_CHASSIS, true, true, &if_pl_ch) != AUTOCORE_OK) {
        fprintf(stderr, "Failed to open SocketCAN interfaces %s / %s\n", pt_if, ch_if);
        return 1;
    }

    static ecu_engine_t eng;
    static ecu_tcu_t tcu;
    static ecu_abs_t abs_ecu;
    static ecu_dashboard_t dash;
    static ecu_gateway_t gw;
    static ecu_security_t sec;
    static autocore_plant_t plant;
    static autocore_control_state_t ctrl;

    autocore_control_init(&ctrl);
    ctrl.driver.throttle_pct = 50.0f;

    (void)ecu_engine_init(&eng, &if_eng, 0ULL);
    (void)ecu_tcu_init(&tcu, &if_tcu, 0ULL);
    (void)ecu_abs_init(&abs_ecu, &if_abs, 0ULL);
    (void)ecu_dashboard_init(&dash, &if_dash, 0ULL);
    (void)ecu_gateway_init(&gw, &if_gw_pt, &if_gw_ch, 0ULL);
    (void)ecu_security_init(&sec, &if_sec_pt, &if_sec_ch, &if_sec_tx, 0ULL);
    (void)autocore_plant_init(&plant, &if_pl_pt, &if_pl_ch);

    autocore_time_us_t now = 0ULL;
    const uint32_t ticks = duration_ms / 10U;
    struct timespec ts = { .tv_sec = 0, .tv_nsec = 10000000L };

    for (uint32_t i = 0U; (i < ticks) && !g_stop; ++i) {
        now += 10000ULL;
        ecu_engine_inputs_t ein = {
            .ignition_on = true,
            .rpm_x4 = autocore_clamp_u16((uint32_t)(plant.engine_rpm * 4.0f), AUTOCORE_ENGINE_RPM_MAX_RAW),
            .throttle_x2 = 100U,
            .load_x2 = (uint8_t)autocore_clamp_u16((uint32_t)(plant.engine_load_pct * 2.0f), AUTOCORE_PCT_MAX_RAW),
            .coolant_temp_raw = 128U,
            .oil_temp_raw = 132U,
            .fuel_rate_x100 = autocore_clamp_u16((uint32_t)(plant.fuel_rate_lh * 100.0f), AUTOCORE_FUEL_RATE_MAX_RAW),
            .fault_inject_mask = 0U
        };
        ecu_engine_set_inputs(&eng, &ein);
        ecu_tcu_inputs_t tin = {
            .requested_mode = AUTOCORE_SHIFT_MODE_D,
            .manual_target_gear = AUTOCORE_GEAR_1,
            .output_shaft_speed_x2 = autocore_clamp_u16((uint32_t)(plant.output_shaft_rpm * 2.0f), AUTOCORE_SHAFT_RPM_MAX_RAW),
            .fault_inject_limp = false
        };
        ecu_tcu_set_inputs(&tcu, &tin);
        ecu_abs_inputs_t ain = {
            .brake_pedal_pct_x2 = 0U,
            .vehicle_ref_speed_x100 = autocore_clamp_u16((uint32_t)(plant.speed_ms * 360.0f), AUTOCORE_SPEED_X100_MAX_RAW),
            .wheel_speed_x10 = {
                autocore_clamp_u16((uint32_t)(plant.wheel_speed_ms[0] * 36.0f), AUTOCORE_WHEEL_X10_MAX_RAW),
                autocore_clamp_u16((uint32_t)(plant.wheel_speed_ms[1] * 36.0f), AUTOCORE_WHEEL_X10_MAX_RAW),
                autocore_clamp_u16((uint32_t)(plant.wheel_speed_ms[2] * 36.0f), AUTOCORE_WHEEL_X10_MAX_RAW),
                autocore_clamp_u16((uint32_t)(plant.wheel_speed_ms[3] * 36.0f), AUTOCORE_WHEEL_X10_MAX_RAW)
            },
            .sensor_fault_inject_mask = 0U
        };
        ecu_abs_set_inputs(&abs_ecu, &ain);

        (void)ecu_engine_step(&eng, now);
        (void)ecu_tcu_step(&tcu, now);
        (void)ecu_abs_step(&abs_ecu, now);
        (void)ecu_gateway_step(&gw, now);
        (void)ecu_security_step(&sec, now, true);
        (void)ecu_dashboard_step(&dash, now);
        autocore_plant_consume_can(&plant);
        autocore_plant_step(&plant, &ctrl, 0.010f);
        (void)nanosleep(&ts, NULL);
    }

    printf("SocketCAN run finished: speed=%.2f km/h gw_fwd=%u+%u sec_inspected=%u sec_events=%u\n",
           (double)(plant.speed_ms * 3.6f),
           (unsigned int)gw.forwarded_pt_to_ch,
           (unsigned int)gw.forwarded_ch_to_pt,
           (unsigned int)sec.total_frames_inspected,
           (unsigned int)sec.total_events);

    autocore_can_close(&if_eng);
    autocore_can_close(&if_tcu);
    autocore_can_close(&if_abs);
    autocore_can_close(&if_dash);
    autocore_can_close(&if_gw_pt);
    autocore_can_close(&if_gw_ch);
    autocore_can_close(&if_sec_pt);
    autocore_can_close(&if_sec_ch);
    autocore_can_close(&if_sec_tx);
    autocore_can_close(&if_pl_pt);
    autocore_can_close(&if_pl_ch);
    return 0;
}
#endif

static void print_usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [options]\n"
            "  --scenario <name>     Built-in scenario (normal_drive, hard_brake_ice, engine_overheat,\n"
            "                        ecu_comm_loss, flood_attack, replay_attack, spoof_attack,\n"
            "                        wrong_bus_attack, anomaly_attack, unknown_id_attack)\n"
            "  --duration-ms <ms>    Run duration for CLI/SocketCAN mode (default 2000)\n"
            "  --jsonl               Stream JSON Lines every 50 ms in CLI mode\n"
            "  --ipc <sock_path>     Run Unix Domain Socket control/telemetry IPC server\n"
            "  --realtime            Advance SIM_TICK every 10 ms in IPC mode\n"
            "  --socketcan           Run on Linux SocketCAN interfaces\n"
            "  --pt-if <name>        Powertrain SocketCAN interface (default vcan0)\n"
            "  --ch-if <name>        Chassis SocketCAN interface (default vcan1)\n"
            "  --list-scenarios      Print available scenarios and exit\n",
            prog);
}

int main(int argc, char **argv) {
    const char *scenario = "normal_drive";
    const char *ipc_path = NULL;
    const char *pt_if = "vcan0";
    const char *ch_if = "vcan1";
    uint32_t duration_ms = 2000U;
    bool jsonl = false;
    bool realtime = false;
    bool socketcan_mode = false;

    for (int i = 1; i < argc; ++i) {
        if ((strcmp(argv[i], "--scenario") == 0) && (i + 1 < argc)) {
            scenario = argv[++i];
        } else if ((strcmp(argv[i], "--duration-ms") == 0) && (i + 1 < argc)) {
            const long v = strtol(argv[++i], NULL, 10);
            if (v > 0L && v <= 600000L) {
                duration_ms = (uint32_t)v;
            }
        } else if (strcmp(argv[i], "--jsonl") == 0) {
            jsonl = true;
        } else if ((strcmp(argv[i], "--ipc") == 0) && (i + 1 < argc)) {
            ipc_path = argv[++i];
        } else if (strcmp(argv[i], "--realtime") == 0) {
            realtime = true;
        } else if (strcmp(argv[i], "--socketcan") == 0) {
            socketcan_mode = true;
        } else if ((strcmp(argv[i], "--pt-if") == 0) && (i + 1 < argc)) {
            pt_if = argv[++i];
        } else if ((strcmp(argv[i], "--ch-if") == 0) && (i + 1 < argc)) {
            ch_if = argv[++i];
        } else if (strcmp(argv[i], "--list-scenarios") == 0) {
            puts("normal_drive hard_brake_ice engine_overheat ecu_comm_loss "
                 "flood_attack replay_attack spoof_attack wrong_bus_attack "
                 "anomaly_attack unknown_id_attack");
            return 0;
        } else {
            print_usage(argv[0]);
            return 1;
        }
    }

    (void)signal(SIGINT, handle_sig);
    (void)signal(SIGTERM, handle_sig);

    if (socketcan_mode) {
#ifdef AUTOCORE_WITH_SOCKETCAN
        return run_socketcan_mode(pt_if, ch_if, duration_ms);
#else
        (void)pt_if;
        (void)ch_if;
        fprintf(stderr, "Built without SocketCAN support (compile with -DAUTOCORE_WITH_SOCKETCAN)\n");
        return 1;
#endif
    }

    static autocore_sim_t sim;
    if (autocore_sim_init(&sim) != AUTOCORE_OK) {
        fprintf(stderr, "Failed to initialize AutoCore simulation\n");
        return 1;
    }

    if (ipc_path != NULL) {
        (void)autocore_sim_load_scenario(&sim, scenario);
        return run_ipc_server(&sim, ipc_path, realtime);
    }

    if (!autocore_sim_load_scenario(&sim, scenario)) {
        fprintf(stderr, "Unknown scenario: %s\n", scenario);
        return 1;
    }

    if (jsonl) {
        char buf[8192];
        const uint32_t steps = duration_ms / 50U;
        for (uint32_t s = 0U; s < steps; ++s) {
            autocore_sim_run_ms(&sim, 50U);
            const int n = format_telemetry_json(&sim, buf, sizeof(buf));
            if (n > 0) {
                fputs(buf, stdout);
            }
        }
    } else {
        autocore_sim_run_ms(&sim, duration_ms);
        print_telemetry_human(stdout, &sim, scenario);
    }

    return 0;
}
