// Standalone 3DS local wireless test using net_link.h only (same API as the game).
// Controls: A = host, B = join, START = exit.
// Sends 1 MB from host to guest and 200 small messages in each direction, verifies
// every byte, and writes results with elapsed times to sdmc:/uds-test.log.

#include <3ds.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "net_link.h"

#define TEST_BUILD       "uds-test-1"
#define BULK_SIZE        (1024u * 1024u)
#define BULK_CHUNK       NET_MAX_MESSAGE
#define SMALL_COUNT      200u
#define SMALL_SIZE       32u
#define MSG_BULK         1
#define MSG_SMALL_H2G    10
#define MSG_SMALL_G2H    20
#define MSG_GUEST_REPORT 30
#define LOG_PATH         "sdmc:/uds-test.log"

typedef struct {
    uint32_t bulk_bytes;
    uint32_t small_rx;
    uint32_t bad_bytes;
    uint32_t elapsed_ms;
} GuestReport;

typedef enum {
    MODE_IDLE,
    MODE_HOST,
    MODE_SEARCH,
    MODE_JOIN,
    MODE_DONE,
} AppMode;

static uint8_t s_bulk_buf[BULK_CHUNK];
static uint8_t s_small_buf[SMALL_SIZE];
static FILE   *s_log;

static void log_line(const char *fmt, ...)
{
    uint32_t t = (uint32_t)osGetTime();
    char line[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    printf("[%lu] %s\n", (unsigned long)t, line);
    if (s_log) {
        fprintf(s_log, "[%lu] %s\n", (unsigned long)t, line);
        fflush(s_log);
    }
}

static uint8_t bulk_byte(uint32_t offset)
{
    return (uint8_t)((offset * 131u + 17u) & 0xFFu);
}

static void fill_small(uint8_t *dst, uint32_t seq, uint8_t seed)
{
    dst[0] = (uint8_t)(seq & 0xFFu);
    dst[1] = (uint8_t)((seq >> 8) & 0xFFu);
    dst[2] = (uint8_t)((seq >> 16) & 0xFFu);
    dst[3] = (uint8_t)((seq >> 24) & 0xFFu);
    for (uint32_t i = 4; i < SMALL_SIZE; i++) {
        dst[i] = (uint8_t)((seq * 29u + i * 17u + seed) & 0xFFu);
    }
}

static bool check_small(const uint8_t *src, size_t size, uint32_t expect_seq, uint8_t seed)
{
    if (size != SMALL_SIZE) return false;
    uint32_t seq = (uint32_t)src[0] | ((uint32_t)src[1] << 8)
                   | ((uint32_t)src[2] << 16) | ((uint32_t)src[3] << 24);
    if (seq != expect_seq) return false;
    for (uint32_t i = 4; i < SMALL_SIZE; i++) {
        if (src[i] != (uint8_t)((expect_seq * 29u + i * 17u + seed) & 0xFFu)) {
            return false;
        }
    }
    return true;
}

static void reset_counters(uint32_t *bulk_sent, uint32_t *bulk_rx,
                           uint32_t *small_sent, uint32_t *small_rx,
                           uint32_t *bad_bytes, bool *report_sent,
                           bool *report_got, uint32_t *xfer_start,
                           bool *xfer_started)
{
    *bulk_sent = 0;
    *bulk_rx = 0;
    *small_sent = 0;
    *small_rx = 0;
    *bad_bytes = 0;
    *report_sent = false;
    *report_got = false;
    *xfer_start = 0;
    *xfer_started = false;
}

int main(void)
{
    gfxInitDefault();
    consoleInit(GFX_TOP, NULL);

    s_log = fopen(LOG_PATH, "w");
    log_line("Freeciv 3DS UDS test (%s)", TEST_BUILD);
    log_line("A: Host  B: Join  START: Exit");

    AppMode mode = MODE_IDLE;
    NetLink *link = NULL;
    NetSearch *search = NULL;
    NetPeerState last_state = NET_PEER_NONE;
    uint32_t search_start_ms = 0, last_search_log = 0;
    uint32_t bulk_sent = 0, bulk_rx = 0, small_sent = 0, small_rx = 0, bad_bytes = 0;
    uint32_t xfer_start_ms = 0, last_progress_ms = 0;
    bool report_sent = false, report_got = false, xfer_started = false;
    bool host_done = false;
    GuestReport report;
    memset(&report, 0, sizeof(report));

    while (aptMainLoop()) {
        hidScanInput();
        u32 down = hidKeysDown();
        if (down & KEY_START) {
            break;
        }
        uint32_t now_ms = (uint32_t)osGetTime();

        if (mode == MODE_IDLE) {
            if (down & KEY_A) {
                reset_counters(&bulk_sent, &bulk_rx, &small_sent, &small_rx,
                               &bad_bytes, &report_sent, &report_got,
                               &xfer_start_ms, &xfer_started);
                host_done = false;
                link = net_local_host_open(TEST_BUILD, "Host");
                if (!link) {
                    log_line("HOST FAIL: net_local_host_open returned NULL");
                    mode = MODE_DONE;
                } else {
                    log_line("HOST open; waiting for guest...");
                    last_state = NET_PEER_NONE;
                    mode = MODE_HOST;
                }
            } else if (down & KEY_B) {
                reset_counters(&bulk_sent, &bulk_rx, &small_sent, &small_rx,
                               &bad_bytes, &report_sent, &report_got,
                               &xfer_start_ms, &xfer_started);
                search = net_local_search_open(TEST_BUILD);
                if (!search) {
                    log_line("JOIN FAIL: net_local_search_open returned NULL");
                    mode = MODE_DONE;
                } else {
                    log_line("JOIN searching for host...");
                    search_start_ms = now_ms;
                    last_search_log = now_ms;
                    mode = MODE_SEARCH;
                }
            }
        } else if (mode == MODE_SEARCH) {
            NetHost found[4];
            int n = net_search_poll(search, now_ms, found, 4);
            for (int i = 0; i < n; i++) {
                if (!found[i].local) continue;
                if (!found[i].same_build) {
                    if (now_ms - last_search_log >= 1000u) {
                        log_line("Found host '%s' (other version)", found[i].name);
                        last_search_log = now_ms;
                    }
                    continue;
                }
                log_line("Found host '%s' ch=%u; joining...", found[i].name, (unsigned)found[i].channel);
                NetHost target = found[i];
                net_search_close(search);
                search = NULL;
                link = net_local_join(TEST_BUILD, "Guest", &target);
                if (!link) {
                    log_line("JOIN FAIL: net_local_join returned NULL");
                    mode = MODE_DONE;
                } else {
                    last_state = NET_PEER_NONE;
                    mode = MODE_JOIN;
                }
                break;
            }
            if (mode == MODE_SEARCH && now_ms - search_start_ms >= 20000u) {
                log_line("JOIN FAIL: search timed out after 20s");
                net_search_close(search);
                search = NULL;
                mode = MODE_DONE;
            }
        } else if (mode == MODE_HOST && link) {
            net_poll(link, now_ms);
            NetPeerState st = net_peer_state(link, 0);
            if (st != last_state) {
                log_line("HOST peer 0 state -> %d (%s)", (int)st, net_peer_error(link, 0));
                last_state = st;
                if (st == NET_PEER_READY && !xfer_started) {
                    xfer_started = true;
                    xfer_start_ms = now_ms;
                    last_progress_ms = now_ms;
                    log_line("HOST connected to '%s'; sending data...", net_peer_name(link, 0));
                }
            }
            if (st == NET_PEER_READY) {
                // Send 200 small messages interleaved with 1 MB bulk chunks.
                while (small_sent < SMALL_COUNT) {
                    fill_small(s_small_buf, small_sent, 0x11);
                    if (!net_send(link, 0, MSG_SMALL_H2G, s_small_buf, SMALL_SIZE)) break;
                    small_sent++;
                }
                while (bulk_sent < BULK_SIZE) {
                    uint32_t chunk = BULK_SIZE - bulk_sent;
                    if (chunk > BULK_CHUNK) chunk = BULK_CHUNK;
                    for (uint32_t i = 0; i < chunk; i++) {
                        s_bulk_buf[i] = bulk_byte(bulk_sent + i);
                    }
                    if (!net_send(link, 0, MSG_BULK, s_bulk_buf, chunk)) break;
                    bulk_sent += chunk;
                }
                if (now_ms - last_progress_ms >= 2000u && !host_done) {
                    log_line("HOST bulk=%lu/%lu small_tx=%lu small_rx=%lu",
                             (unsigned long)bulk_sent, (unsigned long)BULK_SIZE,
                             (unsigned long)small_sent, (unsigned long)small_rx);
                    last_progress_ms = now_ms;
                }
            }
            int peer, type;
            const void *data;
            size_t size;
            while (net_receive(link, &peer, &type, &data, &size)) {
                if (type == MSG_SMALL_G2H) {
                    if (!check_small((const uint8_t *)data, size, small_rx, 0x77)) {
                        bad_bytes++;
                    }
                    small_rx++;
                } else if (type == MSG_GUEST_REPORT && size == sizeof(report)) {
                    memcpy(&report, data, sizeof(report));
                    report_got = true;
                }
            }
            if (report_got && small_rx == SMALL_COUNT && !host_done) {
                host_done = true;
                uint32_t elapsed = now_ms - xfer_start_ms;
                uint32_t total_bad = bad_bytes + report.bad_bytes;
                bool ok = (total_bad == 0) && (report.bulk_bytes == BULK_SIZE)
                          && (report.small_rx == SMALL_COUNT) && (small_rx == SMALL_COUNT);
                double kbps = elapsed > 0 ? ((double)BULK_SIZE / 1024.0) / ((double)elapsed / 1000.0) : 0.0;
                log_line("HOST %s: elapsed=%lums (%.1f KB/s) guest_bulk=%lu guest_small=%lu host_small=%lu bad=%lu",
                         ok ? "PASS" : "FAIL", (unsigned long)elapsed, kbps,
                         (unsigned long)report.bulk_bytes, (unsigned long)report.small_rx,
                         (unsigned long)small_rx, (unsigned long)total_bad);
                mode = MODE_DONE;
            } else if (st == NET_PEER_LOST && !host_done) {
                log_line("HOST FAIL: guest lost: %s", net_peer_error(link, 0));
                mode = MODE_DONE;
            }
        } else if (mode == MODE_JOIN && link) {
            net_poll(link, now_ms);
            NetPeerState st = net_peer_state(link, 0);
            if (st != last_state) {
                log_line("JOIN peer 0 state -> %d (%s)", (int)st, net_peer_error(link, 0));
                last_state = st;
                if (st == NET_PEER_READY && !xfer_started) {
                    xfer_started = true;
                    xfer_start_ms = now_ms;
                    last_progress_ms = now_ms;
                    log_line("JOIN connected to '%s'; transferring...", net_peer_name(link, 0));
                }
            }
            if (st == NET_PEER_READY) {
                while (small_sent < SMALL_COUNT) {
                    fill_small(s_small_buf, small_sent, 0x77);
                    if (!net_send(link, 0, MSG_SMALL_G2H, s_small_buf, SMALL_SIZE)) break;
                    small_sent++;
                }
            }
            int peer, type;
            const void *data;
            size_t size;
            while (net_receive(link, &peer, &type, &data, &size)) {
                if (type == MSG_BULK) {
                    const uint8_t *p = (const uint8_t *)data;
                    for (size_t i = 0; i < size; i++) {
                        if (p[i] != bulk_byte(bulk_rx + (uint32_t)i)) {
                            bad_bytes++;
                        }
                    }
                    bulk_rx += (uint32_t)size;
                } else if (type == MSG_SMALL_H2G) {
                    if (!check_small((const uint8_t *)data, size, small_rx, 0x11)) {
                        bad_bytes++;
                    }
                    small_rx++;
                }
            }
            if (st == NET_PEER_READY && now_ms - last_progress_ms >= 2000u && !report_sent) {
                log_line("JOIN bulk=%lu/%lu small_rx=%lu small_tx=%lu bad=%lu",
                         (unsigned long)bulk_rx, (unsigned long)BULK_SIZE,
                         (unsigned long)small_rx, (unsigned long)small_sent,
                         (unsigned long)bad_bytes);
                last_progress_ms = now_ms;
            }
            if (st == NET_PEER_READY && bulk_rx >= BULK_SIZE && small_rx >= SMALL_COUNT
                && small_sent >= SMALL_COUNT && !report_sent) {
                uint32_t elapsed = now_ms - xfer_start_ms;
                report.bulk_bytes = bulk_rx;
                report.small_rx = small_rx;
                report.bad_bytes = bad_bytes;
                report.elapsed_ms = elapsed;
                if (net_send(link, 0, MSG_GUEST_REPORT, &report, sizeof(report))) {
                    report_sent = true;
                    double kbps = elapsed > 0 ? ((double)BULK_SIZE / 1024.0) / ((double)elapsed / 1000.0) : 0.0;
                    bool ok = (bad_bytes == 0 && bulk_rx == BULK_SIZE && small_rx == SMALL_COUNT);
                    log_line("JOIN %s: elapsed=%lums (%.1f KB/s) bulk=%lu small=%lu bad=%lu",
                             ok ? "PASS" : "FAIL", (unsigned long)elapsed, kbps,
                             (unsigned long)bulk_rx, (unsigned long)small_rx,
                             (unsigned long)bad_bytes);
                    mode = MODE_DONE;
                }
            } else if (st == NET_PEER_LOST && !report_sent) {
                log_line("JOIN FAIL: host lost: %s", net_peer_error(link, 0));
                mode = MODE_DONE;
            }
        } else if (mode == MODE_DONE && link) {
            // Keep polling so final report / FIN drains cleanly.
            net_poll(link, now_ms);
        }

        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }

    if (search) net_search_close(search);
    if (link) net_close(link);
    log_line("Exiting.");
    if (s_log) fclose(s_log);
    gfxExit();
    return 0;
}
