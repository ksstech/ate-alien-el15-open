// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_sim.c — Host-native EL15 SCPI simulator (TCP raw socket, default port 5025)
// Simulates physical load response + CC/CV/CR/CP + battery discharge + faults.
#include "el15_cal.h"
#include "el15_config.h"
#include "el15_ctrl.h"
#include "el15_scpi.h"
#include "el15_tran.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static el15_ctrl_t       g_ctrl;
static el15_prof_store_t g_prof;
static el15_disp_pwr_t   g_disp;
static el15_hist_t       g_hist;
static el15_hist_t       g_hist_freeze;
static el15_storage_t    g_storage;
static el15_ota_t        g_ota;
static el15_cal_t        g_cal;
static el15_tran_rt_t    g_tran_rt;
static uint8_t           g_nor_mem[64U * 2048U];
static int g_client_fd = -1;

static int sim_nor_rd(uint32_t b, uint32_t o, void *p, uint32_t l, void *c) { (void)c; memcpy(p, &g_nor_mem[b * 2048U + o], l); return 0; }
static int sim_nor_wr(uint32_t b, uint32_t o, const void *p, uint32_t l, void *c) {
    (void)c;
    const uint8_t *s = (const uint8_t *)p;
    uint8_t *d = &g_nor_mem[b * 2048U + o];
    for (uint32_t i = 0U; i < l; i++) d[i] &= s[i];
    return 0;
}
static int sim_nor_er(uint32_t b, void *c) { (void)c; memset(&g_nor_mem[b * 2048U], 0xFF, 2048U); return 0; }

static void sim_gate_off(void)
{
    vEl15TranDisarm(&g_tran_rt, &g_ctrl);
    g_ctrl.load_on = false;
}

static bool sim_tran_trig(void *ud)
{
    (void)ud;
    if (!g_tran_rt.bArmed || bEl15TranConfigChanged(&g_tran_rt, &g_ctrl)) {
        if (!bEl15TranArm(&g_tran_rt, &g_ctrl, &g_cal, NULL, NULL)) {
            return false;
        }
    }
    return bEl15TranTrigger(&g_tran_rt, &g_ctrl, NULL, NULL);
}

static int sim_write(const void *p, int n, void *ud)
{
    (void)ud;
    if (g_client_fd < 0 || n <= 0) {
        return 0;
    }
    return (int)send(g_client_fd, p, (size_t)n, 0);
}

static void sim_step_physics(float src_v, float dt_s)
{
    float v = src_v;
    float i = 0.0f;
    if (g_ctrl.load_on) {
        if (g_ctrl.opmode == EL15_OPMODE_TRAN) {
            if (!g_tran_rt.bArmed || bEl15TranConfigChanged(&g_tran_rt, &g_ctrl)) {
                (void)bEl15TranArm(&g_tran_rt, &g_ctrl, &g_cal, NULL, NULL);
            }
            i = (g_ctrl.tran.active_lvl == (uint8_t)EL15_TRAN_LVL_B)
                    ? g_ctrl.tran.level_b_a : g_ctrl.tran.level_a_a;
        } else if (g_ctrl.opmode == EL15_OPMODE_LIST && g_ctrl.list.running) {
            const el15_list_step_t *psS = &g_ctrl.list.steps[g_ctrl.list.active_step];
            switch (psS->func) {
            case EL15_FUNC_CURR: i = psS->level; break;
            case EL15_FUNC_VOLT: i = (v > psS->level) ? (v - psS->level) * 2.0f : 0.0f; break;
            case EL15_FUNC_RES:  i = (psS->level > 0.01f) ? v / psS->level : 0.0f; break;
            case EL15_FUNC_POW:  i = (v > 0.05f) ? psS->level / v : 0.0f; break;
            }
        } else {
            switch (g_ctrl.func) {
            case EL15_FUNC_CURR: i = g_ctrl.curr_a; break;
            case EL15_FUNC_VOLT: i = (v > g_ctrl.volt_v) ? (v - g_ctrl.volt_v) * 2.0f : 0.0f; break;
            case EL15_FUNC_RES:  i = (g_ctrl.res_ohm > 0.01f) ? v / g_ctrl.res_ohm : 0.0f; break;
            case EL15_FUNC_POW:  i = (v > 0.05f) ? g_ctrl.pow_w / v : 0.0f; break;
            }
        }
        if (i > 12.5f) i = 12.5f;
    }
    float temp = 28.0f + (v * i) * 0.35f;
    el15_ctrl_update_meas(&g_ctrl, v, i, temp, dt_s, 0);
    vEl15HistPush(&g_hist, (int32_t)(v * 10000.0f), (int32_t)(i * 10000.0f));
}

int main(int argc, char **argv)
{
    int port = 5025;
    if (argc > 1) {
        port = atoi(argv[1]);
    }

    el15_ctrl_init(&g_ctrl, sim_gate_off);
    vEl15CalInitDefaults(&g_cal);
    vEl15ProfInit(&g_prof);
    vEl15DispPwrInit(&g_disp, 0U);
    vEl15HistInit(&g_hist);
    memset(g_nor_mem, 0xFF, sizeof(g_nor_mem));
    el15_blkdev_t sim_dev = { sim_nor_rd, sim_nor_wr, sim_nor_er, NULL, 2048U, 64U };
    (void)xEl15StorageMount(&g_storage, &sim_dev, true);
    vEl15OtaInit(&g_ota, &g_storage);
    el15_scpi_init(&g_ctrl, "ALIENTEK,EL15-OPEN,SIM0001," EL15_FW_VERSION "-HW2.0");
    vEl15ScpiBindEnv(&g_prof, &g_disp, &g_hist);
    vEl15ScpiBindTraceFreeze(&g_hist_freeze, NULL);
    vEl15ScpiBindStorage(&g_storage, &g_ota);
    vEl15ScpiBindTranTrigCb(sim_tran_trig, NULL);
    sim_step_physics(12.0, 0.0);

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        perror("socket");
        return 1;
    }
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port        = htons((uint16_t)port);

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(srv, 1) != 0) {
        perror("bind/listen");
        close(srv);
        return 1;
    }
    fprintf(stderr, "[el15-sim] Listening on 127.0.0.1:%d (SCPI-RAW)\n", port);

    for (;;) {
        int fd = accept(srv, NULL, NULL);
        if (fd < 0) {
            break;
        }
        g_client_fd = fd;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));

        scpi_asm_t asm_st;
        vScpiAsmInit(&asm_st);
        scpi_t ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.pfWrite = sim_write;
        ctx.Chan    = 0;

        uint8_t buf[256];
        for (;;) {
            ssize_t n = recv(fd, buf, sizeof(buf), 0);
            if (n <= 0) {
                break;
            }
            for (ssize_t k = 0; k < n; k++) {
                int rv = xScpiAsmFeed(&asm_st, buf[k]);
                if (rv == scpiASM_LINE) {
                    sim_step_physics(12.0, 0.1);
                    vScpiExec(&ctx, asm_st.acBuf);
                    sim_step_physics(12.0, 0.0);
                } else if (rv == scpiASM_REJECT) {
                    vScpiError(&ctx, asm_st.Err, NULL);
                }
            }
        }
        close(fd);
        g_client_fd = -1;
    }

    close(srv);
    return 0;
}
