// SPDX-License-Identifier: MIT
// Gadgetbridge "Bangle.js" over BLE: Nordic UART service on NimBLE.
//
// Security: only bonded phones are trusted. A connection is accepted once it is encrypted with a
// stored bond; a phone without one can pair ("Just Works") only while the «Телефон қосу» screen is
// open (hal_phone_pairing). Anything else is disconnected. Lines from the phone are parsed in the
// NimBLE host task and handed to the LVGL task through a queue; notification text stays on the device.
#include "ble_gb.h"
#include "adpcm.h"
#include "board.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "hal.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "ble_gb";

#define DEVICE_NAME    "Bangle.js Edith"
#define EVENT_QUEUE    8
#define TX_QUEUE       8
#define TX_LINE_MAX    1000      /* a question carries our state */
#define VOICE_BLOCK    480       /* samples in a block: 244 bytes, one notification */
#define VOICE_TAIL_MS  60        /* the recorder may still add its last 20 ms */
#define TRUST_WAIT_MS  15000     /* a connection must be encrypted with a bond within this time */
#define CONN_NONE      0xFFFF

/* 6e400001-b5a3-f393-e0a9-e50e24dcca9e and its RX (…02, phone writes) / TX (…03, we notify) */
static const ble_uuid128_t NUS_SVC = BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3,
                                                      0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e);
static const ble_uuid128_t NUS_RX = BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3,
                                                     0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e);
static const ble_uuid128_t NUS_TX = BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3,
                                                     0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e);

static const ble_uuid128_t VOICE_TX = BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3,
                                                       0xa3, 0xb5, 0x04, 0x00, 0x40, 0x6e);   /* ours: ADPCM blocks */

typedef struct { char s[TX_LINE_MAX]; } tx_line_t;

static volatile bool s_ready;              /* host synced */
static volatile bool s_mute;               /* the last try to advertise failed */
static uint8_t s_own_addr_type;
static volatile uint16_t s_conn = CONN_NONE;
static volatile bool s_trusted;
static volatile bool s_pairing;
static volatile bool s_voice_ok = true;    /* the owner lets Edith speak now */
static volatile bool s_music_ok = true;
static volatile int s_bonds;
static int64_t s_conn_at_ms;
static uint16_t s_tx_handle, s_voice_handle;
static uint16_t s_mtu = 23;
static QueueHandle_t s_events, s_tx;
static EXT_RAM_BSS_ATTR gb_rx_t s_rx;                       /* host task only */
static EXT_RAM_BSS_ATTR gb_event_t s_ev;                    /* host task only */
static EXT_RAM_BSS_ATTR tx_line_t s_tx_cur, s_tx_new;   /* LVGL task only */
static size_t s_tx_off;
static bool s_tx_busy;
/* the question being streamed; LVGL task only */
static struct {
    bool     on, ending;
    int64_t  stopped_at;
    size_t   sent;                         /* samples */
    uint8_t  tag;
    adpcm_t  st;
} s_voice;
static EXT_RAM_BSS_ATTR char s_voice_state[TX_LINE_MAX - 80];

static int gap_event(struct ble_gap_event *ev, void *arg);

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void count_bonds(void)
{
    ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS];
    int n = 0;
    if (ble_store_util_bonded_peers(peers, &n, CONFIG_BT_NIMBLE_MAX_BONDS) != 0) n = 0;
    s_bonds = n;
}

/* Advertise while pairing is open or a bonded phone may come back; fast while pairing. */
static void adv_update(void)
{
    if (!s_ready) return;
    if (ble_gap_adv_active()) ble_gap_adv_stop();
    if (s_conn != CONN_NONE || (!s_pairing && s_bonds == 0)) return;

    struct ble_hs_adv_fields f;
    memset(&f, 0, sizeof(f));
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.name = (const uint8_t *)DEVICE_NAME;
    f.name_len = sizeof(DEVICE_NAME) - 1;
    f.name_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&f);
    struct ble_hs_adv_fields r;
    memset(&r, 0, sizeof(r));
    r.uuids128 = &NUS_SVC;
    r.num_uuids128 = 1;
    r.uuids128_is_complete = 1;
    if (rc == 0) rc = ble_gap_adv_rsp_set_fields(&r);

    struct ble_gap_adv_params p;
    memset(&p, 0, sizeof(p));
    p.conn_mode = BLE_GAP_CONN_MODE_UND;
    p.disc_mode = BLE_GAP_DISC_MODE_GEN;
    p.itvl_min = s_pairing ? BLE_GAP_ADV_FAST_INTERVAL1_MIN : 800;   /* 30 ms / 500 ms */
    p.itvl_max = s_pairing ? BLE_GAP_ADV_FAST_INTERVAL1_MAX : 960;
    if (rc == 0) rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &p, gap_event, NULL);
    s_mute = rc != 0;
    if (rc != 0) ESP_LOGW(TAG, "advertising failed: %d", rc);
}

/* ---- GATT -------------------------------------------------------------------------------------- */
static void on_line(const char *line, void *u)
{
    (void)u;
    if (!gb_parse_line(line, &s_ev)) return;
    if (s_ev.type == GB_SAY) {   /* right here, in step with the sound that follows */
        if (!s_ev.on) audio_voice_end();
        else if (s_ev.music ? s_music_ok : s_voice_ok) audio_voice_begin();
        else audio_voice_abort();   /* and what came before does not go on with the new sound */
    }
    if (xQueueSend(s_events, &s_ev, 0) != pdTRUE) ESP_LOGW(TAG, "event queue full");
}

static int rx_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)attr;
    (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    if (conn != s_conn || !s_trusted) return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    static uint8_t buf[512];
    uint16_t len = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf), &len) != 0) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    if (len && buf[0] == GB_SOUND) {
        static EXT_RAM_BSS_ATTR int16_t pcm[1024];
        const size_t n = adpcm_decode(buf + 1, len - 1u, pcm, 1024, NULL);
        audio_voice_push((const uint8_t *)pcm, n * 2, 0);
        return 0;
    }
    gb_rx_feed(&s_rx, buf, len, on_line, NULL);
    return 0;
}

static int tx_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn;
    (void)attr;
    (void)ctxt;
    (void)arg;
    return BLE_ATT_ERR_READ_NOT_PERMITTED;   /* notify only */
}

static const struct ble_gatt_svc_def SVCS[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &NUS_SVC.u,
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = &NUS_RX.u,
                .access_cb = rx_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC,
            },
            {
                .uuid = &NUS_TX.u,
                .access_cb = tx_access,
                .val_handle = &s_tx_handle,
                .flags = BLE_GATT_CHR_F_NOTIFY,
            },
            {
                .uuid = &VOICE_TX.u,
                .access_cb = tx_access,
                .val_handle = &s_voice_handle,
                .flags = BLE_GATT_CHR_F_NOTIFY,
            },
            { 0 },
        },
    },
    { 0 },
};

/* ---- GAP --------------------------------------------------------------------------------------- */
static void drop(uint16_t conn, const char *why)
{
    ESP_LOGW(TAG, "dropping connection: %s", why);
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
}

static int gap_event(struct ble_gap_event *ev, void *arg)
{
    (void)arg;
    struct ble_gap_conn_desc desc;
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (ev->connect.status != 0) {
            adv_update();
            return 0;
        }
        s_conn = ev->connect.conn_handle;
        s_trusted = false;
        s_mtu = 23;
        s_conn_at_ms = now_ms();
        gb_rx_init(&s_rx);
        ble_gap_security_initiate(s_conn);   /* restore a bond, or pair if pairing is open */
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnected (%d)", ev->disconnect.reason);
        s_conn = CONN_NONE;
        s_trusted = false;
        adv_update();
        return 0;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if (ev->enc_change.status != 0) {
            drop(ev->enc_change.conn_handle, "encryption failed");
            return 0;
        }
        if (ble_gap_conn_find(ev->enc_change.conn_handle, &desc) == 0 && desc.sec_state.bonded) {
            s_trusted = true;
            count_bonds();
            ESP_LOGI(TAG, "phone connected");
        } else {
            drop(ev->enc_change.conn_handle, "not bonded");
        }
        return 0;
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        /* a bonded phone lost its keys: allow a fresh pairing only while pairing is open */
        if (!s_pairing) return BLE_GAP_REPEAT_PAIRING_IGNORE;
        if (ble_gap_conn_find(ev->repeat_pairing.conn_handle, &desc) == 0) ble_store_util_delete_peer(&desc.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    case BLE_GAP_EVENT_MTU:
        s_mtu = ev->mtu.value;
        return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        adv_update();
        return 0;
    default:
        return 0;
    }
}

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_own_addr_type);
    s_ready = true;
    count_bonds();
    adv_update();
}

static void on_reset(int reason) { ESP_LOGW(TAG, "host reset: %d", reason); }

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_store_config_init(void);

esp_err_t ble_gb_init(void)
{
    s_events = xQueueCreateWithCaps(EVENT_QUEUE, sizeof(gb_event_t), MALLOC_CAP_SPIRAM);
    s_tx = xQueueCreateWithCaps(TX_QUEUE, sizeof(tx_line_t), MALLOC_CAP_SPIRAM);
    if (!s_events || !s_tx) return ESP_ERR_NO_MEM;
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) return err;

    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;   /* "Just Works" */
    ble_hs_cfg.sm_bonding = 0;                      /* only while pairing is open */
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc = ble_gatts_count_cfg(SVCS);
    if (rc == 0) rc = ble_gatts_add_svcs(SVCS);
    if (rc == 0) rc = ble_svc_gap_device_name_set(DEVICE_NAME);
    if (rc != 0) {
        ESP_LOGE(TAG, "GATT setup failed: %d", rc);
        return ESP_FAIL;
    }
    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

/* ---- hal.h ------------------------------------------------------------------------------------- */
hal_phone_state_t hal_phone_state(void)
{
    if (s_conn != CONN_NONE && s_trusted) return HAL_PHONE_CONNECTED;
    if (s_pairing) return HAL_PHONE_PAIRING;
    return s_bonds > 0 ? HAL_PHONE_WAITING : HAL_PHONE_OFF;
}

bool hal_phone_works(void) { return s_ready && !s_mute; }

void hal_phone_pairing(bool open)
{
    if (s_pairing == open) return;
    s_pairing = open;
    ble_hs_cfg.sm_bonding = open ? 1 : 0;
    adv_update();
}

bool hal_phone_send(const char *line)
{
    if (!s_tx || hal_phone_state() != HAL_PHONE_CONNECTED) return false;
    strlcpy(s_tx_new.s, line, sizeof(s_tx_new.s));
    return xQueueSend(s_tx, &s_tx_new, 0) == pdTRUE;
}

void hal_phone_voice_allow(bool voice, bool music)
{
    s_voice_ok = voice;
    s_music_ok = music;
}
void hal_voice_stop(void) { audio_voice_abort(); }

bool hal_phone_voice_start(bool pre)
{
    if (hal_phone_state() != HAL_PHONE_CONNECTED || !audio_rec_start(pre)) return false;
    memset(&s_voice, 0, sizeof(s_voice));
    s_voice.on = true;
    gb_fmt_voice(s_tx_new.s, sizeof(s_tx_new.s), "start", 0, NULL);
    xQueueSend(s_tx, &s_tx_new, 0);
    return true;
}

void hal_phone_voice_stop(const char *state_json)
{
    audio_rec_halt();
    if (!s_voice.on) return;
    strlcpy(s_voice_state, state_json, sizeof(s_voice_state));
    s_voice.ending = true;
    s_voice.stopped_at = now_ms();
}

void hal_phone_voice_cancel(void)
{
    audio_rec_halt();
    if (!s_voice.on) return;
    s_voice.on = false;
    gb_fmt_voice(s_tx_new.s, sizeof(s_tx_new.s), "cancel", 0, NULL);
    xQueueSend(s_tx, &s_tx_new, 0);
}

/* Sends what has been recorded since the last poll. A block that finds no room is encoded again next time. */
static void voice_pump(uint16_t conn)
{
    if (!s_voice.on) return;
    const bool all = s_voice.ending && now_ms() - s_voice.stopped_at >= VOICE_TAIL_MS;
    size_t n;
    const int16_t *pcm = audio_rec_peek(&n);
    const size_t fits = s_mtu > 3 + ADPCM_HEAD ? ((size_t)s_mtu - 3 - ADPCM_HEAD) * 2 : 0;
    const size_t block = fits < VOICE_BLOCK ? fits : VOICE_BLOCK;
    for (int i = 0; i < 12 && block && n > s_voice.sent; i++) {
        size_t k = n - s_voice.sent;
        if (k < block && !all) return;
        if (k > block) k = block;
        k &= ~(size_t)1;
        if (!k) break;
        uint8_t buf[ADPCM_HEAD + VOICE_BLOCK / 2];
        adpcm_t st = s_voice.st;
        const size_t len = adpcm_encode(&st, pcm + s_voice.sent, k, s_voice.tag, buf);
        struct os_mbuf *om = ble_hs_mbuf_from_flat(buf, (uint16_t)len);
        if (!om || ble_gatts_notify_custom(conn, s_voice_handle, om) != 0) return;
        s_voice.st = st;
        s_voice.tag++;
        s_voice.sent += k;
    }
    if (!all || n > s_voice.sent + 1) return;
    gb_fmt_voice(s_tx_new.s, sizeof(s_tx_new.s), "end", (uint32_t)s_voice.sent, s_voice_state);
    if (xQueueSend(s_tx, &s_tx_new, 0) == pdTRUE) s_voice.on = false;
}

/* Sends queued lines in MTU-3 chunks; a chunk that does not fit (no mbufs) is retried next poll. */
static void tx_pump(void)
{
    const uint16_t conn = s_conn;
    if (conn == CONN_NONE || !s_trusted) {
        s_tx_busy = false;
        s_voice.on = false;
        xQueueReset(s_tx);
        return;
    }
    voice_pump(conn);
    for (int chunks = 0; chunks < 6; chunks++) {
        if (!s_tx_busy) {
            if (xQueueReceive(s_tx, &s_tx_cur, 0) != pdTRUE) return;
            s_tx_busy = true;
            s_tx_off = 0;
        }
        size_t len = strlen(s_tx_cur.s);
        size_t room = s_mtu > 3 ? (size_t)s_mtu - 3 : 20;
        size_t n = len - s_tx_off < room ? len - s_tx_off : room;
        struct os_mbuf *om = ble_hs_mbuf_from_flat(s_tx_cur.s + s_tx_off, (uint16_t)n);
        if (!om || ble_gatts_notify_custom(conn, s_tx_handle, om) != 0) return;   /* om is consumed */
        s_tx_off += n;
        if (s_tx_off >= len) s_tx_busy = false;
    }
}

bool hal_phone_poll(gb_event_t *out)
{
    if (!s_events) return false;
    const uint16_t conn = s_conn;
    if (conn != CONN_NONE && !s_trusted && now_ms() - s_conn_at_ms > TRUST_WAIT_MS) {
        s_conn_at_ms = now_ms();   /* once per wait */
        drop(conn, "no bond");
    }
    tx_pump();
    return xQueueReceive(s_events, out, 0) == pdTRUE;
}

void hal_phone_forget(void)
{
    const uint16_t conn = s_conn;
    if (conn != CONN_NONE) drop(conn, "forgotten");
    ble_store_clear();
    s_bonds = 0;
    adv_update();
}
