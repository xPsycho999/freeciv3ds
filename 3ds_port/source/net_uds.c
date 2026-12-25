// 3DS local wireless (nwm::UDS) backend for net_link.c.
// Compiled only for the console build (__3DS__).
// Blocking UDS calls (scan, create, connect) run on short-lived worker threads so
// the main thread never waits longer than a frame.

#ifdef __3DS__

#include "net_uds.h"
#include "net_link_internal.h"
#include "net_dgram.h"

#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UDS_HOST_GONE_MS     4000u
#define UDS_WORKER_STACK     (32 * 1024)
#define UDS_SCAN_INTERVAL_MS 350u
#define UDS_JOIN_TRIES       6
#define UDS_JOIN_RETRY_MS    250u

static const char k_passphrase[] = "freeciv3ds-uds";

// Application data carried inside UDS beacons (64 bytes <= 0xC8 max).
typedef struct {
    char magic[8];
    char build[NET_BUILD_LEN];
    char name[NET_NAME_LEN];
} UdsAppData;

static LightLock s_svc_lock;
static bool      s_svc_lock_init;
static int       s_uds_refs;

static void ensure_svc_lock(void)
{
    if (!s_svc_lock_init) {
        LightLock_Init(&s_svc_lock);
        s_svc_lock_init = true;
    }
}

static Result uds_acquire(const char *username)
{
    ensure_svc_lock();
    LightLock_Lock(&s_svc_lock);
    Result rc = 0;
    if (s_uds_refs == 0) {
        // Libctru truncates username to 10 UTF-8 characters when converting to UTF-16.
        char short_name[11];
        memset(short_name, 0, sizeof(short_name));
        if (username && username[0]) {
            snprintf(short_name, sizeof(short_name), "%s", username);
        }
        rc = udsInit(FC3DS_UDS_SHAREDMEM, short_name[0] ? short_name : NULL);
    }
    if (R_SUCCEEDED(rc)) {
        s_uds_refs++;
    }
    LightLock_Unlock(&s_svc_lock);
    return rc;
}

static void uds_release(void)
{
    ensure_svc_lock();
    LightLock_Lock(&s_svc_lock);
    if (s_uds_refs > 0) {
        s_uds_refs--;
        if (s_uds_refs == 0) {
            udsExit();
        }
    }
    LightLock_Unlock(&s_svc_lock);
}

static void copy_str(char *dst, size_t size, const char *src)
{
    memset(dst, 0, size);
    snprintf(dst, size, "%s", src ? src : "");
}

static UdsAppData make_appdata(const char *build, const char *name)
{
    UdsAppData app;
    memset(&app, 0, sizeof(app));
    memcpy(app.magic, FC3DS_UDS_APPDATA_MAGIC, sizeof(app.magic));
    copy_str(app.build, sizeof(app.build), build);
    copy_str(app.name, sizeof(app.name), name);
    return app;
}

static s32 worker_prio(void)
{
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio += 1;
    if (prio > 0x3F) prio = 0x3F;
    return prio;
}

static void sleep_ms(uint32_t ms)
{
    svcSleepThread((s64)ms * 1000000LL);
}

// --- NetRadio implementation --------------------------------------------------

struct NetRadio {
    bool           is_host;
    char           build[NET_BUILD_LEN];
    char           name[NET_NAME_LEN];
    NetHost        target; // guest join target
    udsBindContext bind;
    bool           has_bind;
    bool           network_up;
    bool           send_fatal;
    uint16_t       known_mask;
    bool           pending_join[UDS_MAXNODES + 1];
    bool           left[UDS_MAXNODES + 1];

    LightLock      lock;
    Thread         thread;
    volatile bool  stop;
    NetRadioState  state;
    char           err[48];
};

static void set_radio_error(NetRadio *r, const char *msg, Result rc)
{
    LightLock_Lock(&r->lock);
    r->state = NET_RADIO_FAILED;
    if (rc != 0) {
        snprintf(r->err, sizeof(r->err), "%s (%08lX)", msg, (unsigned long)rc);
    } else {
        copy_str(r->err, sizeof(r->err), msg);
    }
    LightLock_Unlock(&r->lock);
}

static void host_worker(void *arg)
{
    NetRadio *r = (NetRadio *)arg;
    udsNetworkStruct net;
    udsGenerateDefaultNetworkStruct(&net, FC3DS_UDS_WLANCOMM_ID, FC3DS_UDS_ID8, NET_MAX_PEERS + 1);
    UdsAppData app = make_appdata(r->build, r->name);
    net.appdata_size = (u8)sizeof(app);
    memcpy(net.appdata, &app, sizeof(app));

    udsBindContext bind;
    memset(&bind, 0, sizeof(bind));
    Result rc = udsCreateNetwork(&net, k_passphrase, sizeof(k_passphrase) - 1,
                                 &bind, FC3DS_UDS_CHANNEL, FC3DS_UDS_RECVBUFSIZE);
    if (R_FAILED(rc)) {
        set_radio_error(r, "Could not host wireless", rc);
        return;
    }

    // Update beacon application data explicitly as well for hardware compatibility.
    Result arc = udsSetApplicationData(&app, sizeof(app));
    if (R_FAILED(arc)) {
        udsUnbind(&bind);
        udsDestroyNetwork();
        set_radio_error(r, "Could not set wireless info", arc);
        return;
    }

    LightLock_Lock(&r->lock);
    r->bind = bind;
    r->has_bind = true;
    r->network_up = true;
    r->known_mask = 1u; // bit 0 is the host node (0x1)
    r->state = NET_RADIO_READY;
    LightLock_Unlock(&r->lock);
}

static bool target_matches(const NetHost *target, const udsNetworkScanInfo *info)
{
    bool has_mac = false;
    for (int i = 0; i < 6; i++) {
        if (target->mac[i] != 0) { has_mac = true; break; }
    }
    if (has_mac && memcmp(target->mac, info->network.host_macaddress, 6) != 0) {
        return false;
    }
    if (target->network_id != 0 && target->network_id != info->network.networkID) {
        return false;
    }
    return true;
}

static void join_worker(void *arg)
{
    NetRadio *r = (NetRadio *)arg;
    u8 *scan_buf = malloc(FC3DS_UDS_SCANBUF_SIZE);
    if (!scan_buf) {
        set_radio_error(r, "Not enough memory", 0);
        return;
    }

    bool has_mac = false;
    for (int i = 0; i < 6; i++) {
        if (r->target.mac[i] != 0) { has_mac = true; break; }
    }

    udsNetworkStruct chosen;
    bool found = false;
    Result last_rc = 0;

    for (int attempt = 0; attempt < UDS_JOIN_TRIES && !r->stop && !found; attempt++) {
        udsNetworkScanInfo *networks = NULL;
        size_t total = 0;
        Result rc = udsScanBeacons(scan_buf, FC3DS_UDS_SCANBUF_SIZE, &networks, &total,
                                   FC3DS_UDS_WLANCOMM_ID, FC3DS_UDS_ID8,
                                   has_mac ? r->target.mac : NULL, false);
        if (R_SUCCEEDED(rc) && networks) {
            for (size_t i = 0; i < total; i++) {
                UdsAppData app;
                size_t got = 0;
                Result grc = udsGetNetworkStructApplicationData(&networks[i].network,
                                                                &app, sizeof(app), &got);
                if (R_FAILED(grc) || got != sizeof(app)) {
                    continue;
                }
                if (memcmp(app.magic, FC3DS_UDS_APPDATA_MAGIC, sizeof(app.magic)) != 0) {
                    continue;
                }
                if (!target_matches(&r->target, &networks[i])) {
                    continue;
                }
                chosen = networks[i].network;
                found = true;
                break;
            }
        } else {
            last_rc = rc;
        }
        free(networks);
        if (!found && !r->stop && attempt + 1 < UDS_JOIN_TRIES) {
            sleep_ms(UDS_JOIN_RETRY_MS);
        }
    }
    free(scan_buf);

    if (r->stop) {
        return;
    }
    if (!found) {
        set_radio_error(r, last_rc ? "Wireless scan failed" : "Host not found", last_rc);
        return;
    }

    udsBindContext bind;
    memset(&bind, 0, sizeof(bind));
    Result rc = udsConnectNetwork(&chosen, k_passphrase, sizeof(k_passphrase) - 1,
                                  &bind, UDS_HOST_NETWORKNODEID, UDSCONTYPE_Client,
                                  FC3DS_UDS_CHANNEL, FC3DS_UDS_RECVBUFSIZE);
    if (R_FAILED(rc)) {
        set_radio_error(r, "Could not join host", rc);
        return;
    }

    LightLock_Lock(&r->lock);
    r->bind = bind;
    r->has_bind = true;
    r->network_up = true;
    r->known_mask = 1u; // host node (0x1)
    r->state = NET_RADIO_READY;
    LightLock_Unlock(&r->lock);
}

static void refresh_connection_status(NetRadio *r)
{
    if (!r->network_up) {
        return;
    }
    // Poll without blocking; also fetch once immediately after READY to avoid missing early joins.
    bool changed = udsWaitConnectionStatusEvent(false, false);
    if (!changed && !r->is_host && (r->known_mask & 1u) == 0) {
        return;
    }
    udsConnectionStatus st;
    memset(&st, 0, sizeof(st));
    if (R_FAILED(udsGetConnectionStatus(&st))) {
        return;
    }
    u16 mask = st.node_bitmask;
    if (r->is_host) {
        for (int i = 1; i < UDS_MAXNODES; i++) {
            uint16_t bit = (uint16_t)(1u << i);
            int node = i + 1;
            bool had = (r->known_mask & bit) != 0;
            bool has = (mask & bit) != 0;
            if (!had && has) {
                r->pending_join[node] = true;
                r->left[node] = false;
            } else if (had && !has) {
                r->pending_join[node] = false;
                r->left[node] = true;
            }
        }
    } else {
        // Host node is bit 0 (NetworkNodeID 0x1).
        if ((r->known_mask & 1u) != 0 && (mask & 1u) == 0) {
            r->left[UDS_HOST_NETWORKNODEID] = true;
        }
    }
    r->known_mask = mask;
}

static NetRadioState uds_radio_state(NetRadio *r, uint32_t now_ms, const char **err_out)
{
    (void)now_ms;
    LightLock_Lock(&r->lock);
    NetRadioState st = r->state;
    if (st == NET_RADIO_FAILED && err_out) {
        *err_out = r->err;
    }
    bool ready = (st == NET_RADIO_READY);
    LightLock_Unlock(&r->lock);
    if (ready) {
        refresh_connection_status(r);
    }
    return st;
}

static uint16_t uds_radio_accept_node(NetRadio *r)
{
    if (!r->is_host) {
        return 0;
    }
    refresh_connection_status(r);
    for (int node = 2; node <= UDS_MAXNODES; node++) {
        if (r->pending_join[node]) {
            r->pending_join[node] = false;
            return (uint16_t)node;
        }
    }
    return 0;
}

static uint16_t uds_radio_host_node(NetRadio *r)
{
    return r->is_host ? 0 : UDS_HOST_NETWORKNODEID;
}

static bool uds_radio_node_left(NetRadio *r, uint16_t node)
{
    if (r->send_fatal) {
        return true;
    }
    if (node == 0 || node > UDS_MAXNODES) {
        return true;
    }
    return r->left[node];
}

static bool uds_radio_send(NetRadio *r, uint16_t dst_node, const void *data, size_t size)
{
    if (!r->network_up || size > UDS_DATAFRAME_MAXSIZE) {
        return false;
    }
    Result rc = udsSendTo(dst_node, FC3DS_UDS_CHANNEL, UDS_SENDFLAG_Default, data, size);
    if (R_SUCCEEDED(rc)) {
        return true;
    }
    if (UDS_CHECK_SENDTO_FATALERROR(rc)) {
        r->send_fatal = true;
    }
    // 0xC86113F0 means the send queue is full temporarily; net_dgram will retry.
    return false;
}

static size_t uds_radio_recv(NetRadio *r, uint16_t *src_node, void *buf, size_t cap)
{
    if (!r->has_bind || !buf || cap == 0) {
        return 0;
    }
    size_t actual = 0;
    u16 src = 0;
    Result rc = udsPullPacket(&r->bind, buf, cap, &actual, &src);
    if (R_FAILED(rc) || actual == 0 || src == 0) {
        return 0;
    }
    *src_node = src;
    return actual;
}

static void uds_radio_eject_node(NetRadio *r, uint16_t node)
{
    if (r->is_host && r->network_up && node >= 2 && node <= UDS_MAXNODES) {
        udsEjectClient(node);
    }
}

static void uds_radio_set_accept_blocked(NetRadio *r, bool blocked)
{
    if (r->is_host && r->network_up) {
        udsSetNewConnectionsBlocked(blocked, true, false);
    }
}

static void uds_radio_close(NetRadio *r)
{
    r->stop = true;
    if (r->thread) {
        threadJoin(r->thread, U64_MAX);
        threadFree(r->thread);
        r->thread = NULL;
    }
    if (r->has_bind) {
        udsUnbind(&r->bind);
        r->has_bind = false;
    }
    if (r->network_up) {
        if (r->is_host) {
            udsDestroyNetwork();
        } else {
            udsDisconnectNetwork();
        }
        r->network_up = false;
    }
    uds_release();
    free(r);
}

static const NetRadioOps s_uds_radio_ops = {
    .state = uds_radio_state,
    .accept_node = uds_radio_accept_node,
    .host_node = uds_radio_host_node,
    .node_left = uds_radio_node_left,
    .send = uds_radio_send,
    .recv = uds_radio_recv,
    .eject_node = uds_radio_eject_node,
    .set_accept_blocked = uds_radio_set_accept_blocked,
    .close = uds_radio_close,
};

NetLink *net_local_host_open(const char *build, const char *name)
{
    if (R_FAILED(uds_acquire(name))) {
        return NULL;
    }
    NetRadio *r = calloc(1, sizeof(*r));
    if (!r) {
        uds_release();
        return NULL;
    }
    LightLock_Init(&r->lock);
    r->is_host = true;
    r->state = NET_RADIO_PENDING;
    copy_str(r->build, sizeof(r->build), build);
    copy_str(r->name, sizeof(r->name), name);

    NetLink *link = net_link_open_radio(true, build, name, r, &s_uds_radio_ops);
    if (!link) {
        free(r);
        uds_release();
        return NULL;
    }
    r->thread = threadCreate(host_worker, r, UDS_WORKER_STACK, worker_prio(), -2, false);
    if (!r->thread) {
        net_close(link);
        return NULL;
    }
    return link;
}

NetLink *net_local_join(const char *build, const char *name, const NetHost *host)
{
    if (R_FAILED(uds_acquire(name))) {
        return NULL;
    }
    NetRadio *r = calloc(1, sizeof(*r));
    if (!r) {
        uds_release();
        return NULL;
    }
    LightLock_Init(&r->lock);
    r->is_host = false;
    r->state = NET_RADIO_PENDING;
    copy_str(r->build, sizeof(r->build), build);
    copy_str(r->name, sizeof(r->name), name);
    if (host) {
        r->target = *host;
    }

    NetLink *link = net_link_open_radio(false, build, name, r, &s_uds_radio_ops);
    if (!link) {
        free(r);
        uds_release();
        return NULL;
    }
    r->thread = threadCreate(join_worker, r, UDS_WORKER_STACK, worker_prio(), -2, false);
    if (!r->thread) {
        net_close(link);
        return NULL;
    }
    return link;
}

// --- NetRadioSearch implementation --------------------------------------------

struct NetRadioSearch {
    char          build[NET_BUILD_LEN];
    LightLock     lock;
    Thread        thread;
    volatile bool stop;
    NetHost       hosts[8];
    int           count;
};

static void search_worker(void *arg)
{
    NetRadioSearch *s = (NetRadioSearch *)arg;
    u8 *scan_buf = malloc(FC3DS_UDS_SCANBUF_SIZE);
    if (!scan_buf) {
        return;
    }

    while (!s->stop) {
        udsNetworkScanInfo *networks = NULL;
        size_t total = 0;
        Result rc = udsScanBeacons(scan_buf, FC3DS_UDS_SCANBUF_SIZE, &networks, &total,
                                   FC3DS_UDS_WLANCOMM_ID, FC3DS_UDS_ID8, NULL, false);
        u64 now_ms = osGetTime();
        if (R_SUCCEEDED(rc) && networks) {
            LightLock_Lock(&s->lock);
            for (size_t i = 0; i < total; i++) {
                UdsAppData app;
                size_t got = 0;
                if (R_FAILED(udsGetNetworkStructApplicationData(&networks[i].network,
                                                                &app, sizeof(app), &got))
                    || got != sizeof(app)
                    || memcmp(app.magic, FC3DS_UDS_APPDATA_MAGIC, sizeof(app.magic)) != 0) {
                    continue;
                }
                NetHost h;
                memset(&h, 0, sizeof(h));
                h.local = true;
                app.name[NET_NAME_LEN - 1] = '\0';
                copy_str(h.name, sizeof(h.name), app.name);
                h.same_build = memcmp(app.build, s->build, sizeof(s->build)) == 0;
                memcpy(h.mac, networks[i].network.host_macaddress, 6);
                h.channel = networks[i].network.channel;
                h.network_id = networks[i].network.networkID;
                h.seen_ms = (uint32_t)now_ms;

                int idx = 0;
                while (idx < s->count
                       && (memcmp(s->hosts[idx].mac, h.mac, 6) != 0
                           || s->hosts[idx].network_id != h.network_id)) {
                    idx++;
                }
                if (idx == (int)(sizeof(s->hosts) / sizeof(s->hosts[0]))) {
                    continue;
                }
                s->hosts[idx] = h;
                if (idx == s->count) {
                    s->count++;
                }
            }
            for (int i = 0; i < s->count; i++) {
                if ((uint32_t)now_ms - s->hosts[i].seen_ms >= UDS_HOST_GONE_MS) {
                    memmove(&s->hosts[i], &s->hosts[i + 1],
                            (size_t)(s->count - i - 1) * sizeof(s->hosts[0]));
                    s->count--;
                    i--;
                }
            }
            LightLock_Unlock(&s->lock);
        }
        free(networks);

        for (uint32_t waited = 0; waited < UDS_SCAN_INTERVAL_MS && !s->stop; waited += 50u) {
            sleep_ms(50u);
        }
    }
    free(scan_buf);
}

static int uds_search_poll(NetRadioSearch *s, uint32_t now_ms, NetHost *out, int max)
{
    (void)now_ms;
    uint32_t cur_ms = (uint32_t)osGetTime();
    LightLock_Lock(&s->lock);
    for (int i = 0; i < s->count; i++) {
        if (cur_ms - s->hosts[i].seen_ms >= UDS_HOST_GONE_MS) {
            memmove(&s->hosts[i], &s->hosts[i + 1],
                    (size_t)(s->count - i - 1) * sizeof(s->hosts[0]));
            s->count--;
            i--;
        }
    }
    int n = s->count < max ? s->count : max;
    if (n > 0) {
        memcpy(out, s->hosts, (size_t)n * sizeof(out[0]));
    }
    LightLock_Unlock(&s->lock);
    return n;
}

static void uds_search_close(NetRadioSearch *s)
{
    s->stop = true;
    if (s->thread) {
        threadJoin(s->thread, U64_MAX);
        threadFree(s->thread);
        s->thread = NULL;
    }
    uds_release();
    free(s);
}

static const NetRadioSearchOps s_uds_search_ops = {
    .poll = uds_search_poll,
    .close = uds_search_close,
};

NetSearch *net_local_search_open(const char *build)
{
    if (R_FAILED(uds_acquire(NULL))) {
        return NULL;
    }
    NetRadioSearch *rs = calloc(1, sizeof(*rs));
    if (!rs) {
        uds_release();
        return NULL;
    }
    LightLock_Init(&rs->lock);
    copy_str(rs->build, sizeof(rs->build), build);

    NetSearch *s = net_search_open_radio(build, rs, &s_uds_search_ops);
    if (!s) {
        free(rs);
        uds_release();
        return NULL;
    }
    rs->thread = threadCreate(search_worker, rs, UDS_WORKER_STACK, worker_prio(), -2, false);
    if (!rs->thread) {
        net_search_close(s);
        return NULL;
    }
    return s;
}

#endif // __3DS__
