/*
    The Xbox Wireless Controller over Bluetooth LE (ADR-007). NimBLE scans for the controller it knows, or any gamepad
    asking to pair; this module connects, pairs, finds the HID service's input reports and turns their notifications
    on, as a GATT client of its own (ESP-IDF 6.1's HID host on NimBLE never subscribes to a report). A report is kept
    as the controller's state; the game's task compares it at each tic and posts Doom's key events, so the engine sees
    only its own task.
*/
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_check.h"
#include "esp_log.h"

#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

#include "doom_cfg.h"
#include "doom_pad.h"

#include "doom_engine.h"
#include "d_event.h"
#include "doomdef.h"
#include "d_main.h"
#include "doomstat.h"
#include "g_game.h"

#define TAG "DoomPad"

void ble_store_config_init(void);   // NimBLE's store in NVS (BT_NIMBLE_NVS_PERSIST)

extern int messageToPrint;          // m_menu.c: a message is up
extern boolean messageNeedsInput;   // m_menu.c: and it asks yes or no

// Bluetooth's numbers: the HID service and its report, the report's reference and the notifications' switch, the
// battery service, and a gamepad's appearance in an advertisement
#define DOOM_PAD_UUID_HID 0x1812
#define DOOM_PAD_UUID_REPORT 0x2a4d
#define DOOM_PAD_UUID_REPORT_MAP 0x2a4b
#define DOOM_PAD_UUID_HID_INFO 0x2a4a
#define DOOM_PAD_UUID_REPORT_REF 0x2908
#define DOOM_PAD_UUID_CCCD 0x2902
#define DOOM_PAD_UUID_BATTERY 0x180f
#define DOOM_PAD_UUID_BATTERY_LEVEL 0x2a19
#define DOOM_PAD_APPEARANCE_GAMEPAD 0x03c4
#define DOOM_PAD_REPORT_INPUT 1

// After a connection that failed, before looking again; how long each step of a connection may take
#define DOOM_PAD_RETRY_MS 1000
#define DOOM_PAD_CONNECT_MS 12000
#define DOOM_PAD_PAIR_MS 15000
#define DOOM_PAD_OP_MS 5000
// What the HID service may hold: its characteristics, and the input reports listened to
#define DOOM_PAD_CHRS_MAX 16
#define DOOM_PAD_INPUTS_MAX 4
// The interval asked for once subscribed, in 1.25 ms: 7.5 to 15 ms, Doom's tic being 28.6 ms; 4 s to time out
#define DOOM_PAD_ITVL_MIN 6
#define DOOM_PAD_ITVL_MAX 12
#define DOOM_PAD_TIMEOUT_10MS 400
// The controller's report (report id 1): sticks, triggers, the D-pad and the buttons, 16 bytes
#define DOOM_PAD_REPORT_LENGTH 16
#define DOOM_PAD_REPORT_MAX 64

// The connection's events, as the pad task waits for them
#define DOOM_PAD_LINKED (1u << 0)
#define DOOM_PAD_ENCRYPTED (1u << 1)
#define DOOM_PAD_FAILED (1u << 2)       // the connection or the pairing failed, or the link went
#define DOOM_PAD_CLOSED (1u << 3)

// The sticks, of their full travel: past WALK a direction is held as a key (strafing, and moving in a menu)
#define DOOM_PAD_WALK 0.30f
// The left stick's walk: nothing inside its dead zone, then as far as it is pushed, up to Doom's walking speed (its
// forwardmove, 25 a tic), its running speed (50) while the stick is clicked in. As the mouse's dy, one to one
#define DOOM_PAD_MOVE_DEAD 0.20f
#define DOOM_PAD_MOVE_WALK 25
#define DOOM_PAD_MOVE_RUN 50
// The right stick's turn: nothing inside its dead zone, then as the square of the push past it, up to TURN_MAX as
// the mouse's dx a tic. PrBoom turns 8 units of angle a dx (mouse sensitivity 10): 120 is 960 a tic, three quarters
// of its fast key turn (1280); 240 was too fast for the glass (the owner, ADR-007)
#define DOOM_PAD_TURN_DEAD 0.12f
#define DOOM_PAD_TURN_MAX 120
// The triggers, 0 to 1023: pressed past this
#define DOOM_PAD_TRIGGER 300

// What the controller holds in Doom: each control's key, pressed until the control lets go
typedef enum {
    DOOM_PAD_SLOT_FORWARD,      // left stick up or down; the D-pad's up or down in a menu
    DOOM_PAD_SLOT_SIDE,         // left stick left or right; the D-pad's left or right in a menu
    DOOM_PAD_SLOT_RUN,
    DOOM_PAD_SLOT_FIRE,
    DOOM_PAD_SLOT_A,
    DOOM_PAD_SLOT_B,
    DOOM_PAD_SLOT_LB,
    DOOM_PAD_SLOT_RB,
    DOOM_PAD_SLOT_VIEW,
    DOOM_PAD_SLOT_MENU,
    DOOM_PAD_SLOTS,
} doom_pad_slot_t;

// A characteristic of the HID service, and where its descriptors end
typedef struct {
    uint16_t def_handle;
    uint16_t val_handle;
    uint16_t end_handle;
    uint16_t uuid;
    uint8_t properties;
} doom_pad_chr_t;

// A report's descriptors, as found
typedef struct {
    uint16_t cccd;
    uint16_t ref;
} doom_pad_dscs_t;

// An input report listened to: its value's handle and its report id
typedef struct {
    uint16_t handle;
    uint8_t id;
} doom_pad_input_t;

static portMUX_TYPE doom_pad_lock = portMUX_INITIALIZER_UNLOCKED;
static doom_pad_status_t doom_pad_now = {.state = DOOM_PAD_OFF, .battery = -1};
static QueueHandle_t doom_pad_found;        // a ble_addr_t to connect to
static EventGroupHandle_t doom_pad_link;    // DOOM_PAD_ bits, set on NimBLE's task
static SemaphoreHandle_t doom_pad_op;       // a GATT operation done, given on NimBLE's task
static volatile int doom_pad_op_status;
static volatile bool doom_pad_scanning;
static volatile bool doom_pad_watching;
static volatile int doom_pad_conn = -1;     // the controller's connection, -1 none
static doom_pad_seen_t doom_pad_seen[DOOM_PAD_SEEN_MAX];

// Found by the pad task, read by NimBLE's task as notifications arrive: written only while none is listened to
static doom_pad_input_t doom_pad_inputs[DOOM_PAD_INPUTS_MAX];
static volatile int doom_pad_input_count;

// The GATT client's results, filled on NimBLE's task while the pad task waits
static uint16_t doom_pad_svc_start, doom_pad_svc_end;
static doom_pad_chr_t doom_pad_chrs[DOOM_PAD_CHRS_MAX];
static int doom_pad_chr_count;
static uint8_t doom_pad_read_value[8];
static uint16_t doom_pad_read_length;

// The game's task only
static int doom_pad_held[DOOM_PAD_SLOTS];
static uint32_t doom_pad_buttons_before;
static doom_pad_state_t doom_pad_state_before = DOOM_PAD_OFF;


static void doom_pad_set_state(doom_pad_state_t state) {
    taskENTER_CRITICAL(&doom_pad_lock);
    doom_pad_now.state = state;
    if (state != DOOM_PAD_CONNECTED) {
        // Lost: the controller's state at rest, so the next tic lets every key go
        doom_pad_now.lx = doom_pad_now.ly = doom_pad_now.rx = doom_pad_now.ry = 0;
        doom_pad_now.lt = doom_pad_now.rt = 0;
        doom_pad_now.hat = 0;
        doom_pad_now.buttons = 0;
    }
    taskEXIT_CRITICAL(&doom_pad_lock);
}


// ---- The report, on NimBLE's task ----

static int doom_pad_axis(const uint8_t *at, bool flip) {
    int value = (int) (at[0] | (at[1] << 8)) - 32768;
    return flip ? -value - 1 : value;
}


static void doom_pad_report(const uint8_t *data, size_t length, size_t report_id) {
    if (length < DOOM_PAD_REPORT_LENGTH || report_id != 1) {
        taskENTER_CRITICAL(&doom_pad_lock);
        doom_pad_now.ignored++;
        taskEXIT_CRITICAL(&doom_pad_lock);
        return;
    }
    uint32_t buttons = 0;
    static const struct {
        uint8_t byte, bit;
        uint32_t button;
    } map[] = {
        {13, 0, DOOM_PAD_BUTTON_A},    {13, 1, DOOM_PAD_BUTTON_B},     {13, 3, DOOM_PAD_BUTTON_X},
        {13, 4, DOOM_PAD_BUTTON_Y},    {13, 6, DOOM_PAD_BUTTON_LB},    {13, 7, DOOM_PAD_BUTTON_RB},
        {14, 2, DOOM_PAD_BUTTON_VIEW}, {14, 3, DOOM_PAD_BUTTON_MENU},  {14, 4, DOOM_PAD_BUTTON_XBOX},
        {14, 5, DOOM_PAD_BUTTON_LS},   {14, 6, DOOM_PAD_BUTTON_RS},    {15, 0, DOOM_PAD_BUTTON_SHARE},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (data[map[i].byte] & (1u << map[i].bit)) {
            buttons |= map[i].button;
        }
    }
    taskENTER_CRITICAL(&doom_pad_lock);
    memcpy(doom_pad_now.last, data, DOOM_PAD_REPORT_LENGTH);
    // The sticks report down and right as larger: up is made positive
    doom_pad_now.lx = doom_pad_axis(data + 0, false);
    doom_pad_now.ly = doom_pad_axis(data + 2, true);
    doom_pad_now.rx = doom_pad_axis(data + 4, false);
    doom_pad_now.ry = doom_pad_axis(data + 6, true);
    doom_pad_now.lt = (data[8] | (data[9] << 8)) & 0x3ff;
    doom_pad_now.rt = (data[10] | (data[11] << 8)) & 0x3ff;
    doom_pad_now.hat = data[12] <= 8 ? data[12] : 0;
    doom_pad_now.buttons = buttons;
    doom_pad_now.reports++;
    taskEXIT_CRITICAL(&doom_pad_lock);
}


static void doom_pad_notified(uint16_t handle, struct os_mbuf *om) {
    uint8_t data[DOOM_PAD_REPORT_MAX];
    uint16_t length = 0;
    if (ble_hs_mbuf_to_flat(om, data, sizeof(data), &length) != 0 && length == 0) {
        return;
    }
    int count = doom_pad_input_count;
    for (int i = 0; i < count; i++) {
        if (doom_pad_inputs[i].handle == handle) {
            doom_pad_report(data, length, doom_pad_inputs[i].id);
            return;
        }
    }
}


// ---- Finding the controller, on NimBLE's task ----

static bool doom_pad_is_bonded(const ble_addr_t *addr) {
    ble_addr_t peers[DOOM_PAD_BONDS_MAX];
    int count = 0;
    if (ble_store_util_bonded_peers(peers, &count, DOOM_PAD_BONDS_MAX) != 0) {
        return false;
    }
    for (int i = 0; i < count; i++) {
        if (ble_addr_cmp(&peers[i], addr) == 0) {
            return true;
        }
    }
    return false;
}


// What an advertiser said, kept for `pad seen`: the scan's view of the air, to see what a controller sends
static void doom_pad_note_seen(const struct ble_gap_disc_desc *disc, const struct ble_hs_adv_fields *fields,
                               bool parsed, bool hid) {
    taskENTER_CRITICAL(&doom_pad_lock);
    int at = -1;
    for (int i = 0; i < DOOM_PAD_SEEN_MAX; i++) {
        if (doom_pad_seen[i].count > 0 && memcmp(doom_pad_seen[i].addr, disc->addr.val, 6) == 0) {
            at = i;
        }
    }
    if (at < 0) {
        // A new advertiser in the first free row, or in place of the one heard least
        at = 0;
        for (int i = 1; i < DOOM_PAD_SEEN_MAX; i++) {
            at = doom_pad_seen[i].count < doom_pad_seen[at].count ? i : at;
        }
        doom_pad_seen[at] = (doom_pad_seen_t) {0};
        memcpy(doom_pad_seen[at].addr, disc->addr.val, 6);
    }
    doom_pad_seen_t *seen = &doom_pad_seen[at];
    seen->addr_type = disc->addr.type;
    seen->event_types |= 1u << (disc->event_type & 7);
    seen->rssi = disc->rssi;
    seen->count++;
    seen->hid = seen->hid || hid;
    if (parsed && fields->appearance_is_present) {
        seen->appearance = fields->appearance;
    }
    if (parsed && fields->name != NULL && fields->name_len > 0) {
        size_t len = fields->name_len < sizeof(seen->name) - 1 ? fields->name_len : sizeof(seen->name) - 1;
        memcpy(seen->name, fields->name, len);
        seen->name[len] = '\0';
    }
    taskEXIT_CRITICAL(&doom_pad_lock);
}


// The controller it knows, by its address, however it advertises; or a gamepad asking to pair, by what its
// advertisement or its scan response says (its appearance, the HID service, or a controller's name)
static bool doom_pad_wanted(const struct ble_gap_disc_desc *disc) {
    struct ble_hs_adv_fields fields;
    bool parsed = ble_hs_adv_parse_fields(&fields, disc->data, disc->length_data) == 0;
    bool hid = false;
    if (parsed) {
        hid = fields.appearance_is_present && fields.appearance == DOOM_PAD_APPEARANCE_GAMEPAD;
        for (int i = 0; i < fields.num_uuids16; i++) {
            hid = hid || ble_uuid_u16(&fields.uuids16[i].u) == DOOM_PAD_UUID_HID;
        }
        hid = hid || (fields.name != NULL && fields.name_len >= 4 && memcmp(fields.name, "Xbox", 4) == 0);
    }
    doom_pad_note_seen(disc, &fields, parsed, hid);
    bool connectable = disc->event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
                       disc->event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND ||
                       disc->event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP;
    if (!connectable) {
        return false;
    }
    return doom_pad_is_bonded(&disc->addr) || hid;
}


static int doom_pad_scan_event(struct ble_gap_event *event, void *arg) {
    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        if (doom_pad_wanted(&event->disc)) {
            ble_addr_t addr = event->disc.addr;
            if (xQueueSend(doom_pad_found, &addr, 0) == pdTRUE) {
                ble_gap_disc_cancel();
                doom_pad_scanning = false;
            }
        }
        return 0;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        doom_pad_scanning = false;
        return 0;
    default:
        return 0;
    }
}


static void doom_pad_scan(void) {
    if (doom_pad_scanning || ble_gap_disc_active()) {
        return;
    }
    uint8_t own_addr_type;
    if (ble_hs_id_infer_auto(0, &own_addr_type) != 0) {
        return;
    }
    struct ble_gap_disc_params params = {
        .itvl = 0x50,
        .window = 0x30,
        .filter_policy = 0,
        .limited = 0,
        .passive = 0,
        // Every advertisement, not each advertiser's first only: a controller already on changes what it says when
        // its pair button is held
        .filter_duplicates = 0,
    };
    if (ble_gap_disc(own_addr_type, BLE_HS_FOREVER, &params, doom_pad_scan_event, NULL) == 0) {
        doom_pad_scanning = true;
    }
}


// ---- The connection, on NimBLE's task ----

static void doom_pad_note_interval(uint16_t handle) {
    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(handle, &desc) == 0) {
        taskENTER_CRITICAL(&doom_pad_lock);
        doom_pad_now.interval_us = desc.conn_itvl * 1250u;
        taskEXIT_CRITICAL(&doom_pad_lock);
    }
}


// A pairing made keeps the newest controller and drops every other pairing; a pairing that failed with a controller
// it knew (one paired elsewhere since) drops that pairing, so the next attempt pairs afresh
static void doom_pad_encrypted(uint16_t handle, int status) {
    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(handle, &desc) != 0) {
        return;
    }
    if (status != 0) {
        ESP_LOGW(TAG, "Pairing failed (%d): the controller's old pairing dropped", status);
        ble_store_util_delete_peer(&desc.peer_id_addr);
        xEventGroupSetBits(doom_pad_link, DOOM_PAD_FAILED);
        return;
    }
    ble_addr_t peers[DOOM_PAD_BONDS_MAX];
    int count = 0;
    if (desc.sec_state.bonded && ble_store_util_bonded_peers(peers, &count, DOOM_PAD_BONDS_MAX) == 0) {
        for (int i = 0; i < count; i++) {
            if (ble_addr_cmp(&peers[i], &desc.peer_id_addr) != 0) {
                ble_store_util_delete_peer(&peers[i]);
            }
        }
    }
    xEventGroupSetBits(doom_pad_link, DOOM_PAD_ENCRYPTED);
}


static int doom_pad_conn_event(struct ble_gap_event *event, void *arg) {
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            doom_pad_conn = event->connect.conn_handle;
            doom_pad_note_interval(event->connect.conn_handle);
            // Encryption with the keys kept, or a pairing ("just works") with a controller asking for one
            ble_gap_security_initiate(event->connect.conn_handle);
            xEventGroupSetBits(doom_pad_link, DOOM_PAD_LINKED);
        }
        else {
            xEventGroupSetBits(doom_pad_link, DOOM_PAD_FAILED);
        }
        return 0;
    case BLE_GAP_EVENT_ENC_CHANGE:
        doom_pad_encrypted(event->enc_change.conn_handle, event->enc_change.status);
        return 0;
    case BLE_GAP_EVENT_CONN_UPDATE:
        doom_pad_note_interval(event->conn_update.conn_handle);
        return 0;
    case BLE_GAP_EVENT_NOTIFY_RX:
        doom_pad_notified(event->notify_rx.attr_handle, event->notify_rx.om);
        return 0;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        if (event->passkey.params.action == BLE_SM_IOACT_NUMCMP) {
            struct ble_sm_io io = {.action = BLE_SM_IOACT_NUMCMP, .numcmp_accept = 1};
            ble_sm_inject_io(event->passkey.conn_handle, &io);
        }
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "Lost, reason %d", event->disconnect.reason);
        doom_pad_conn = -1;
        doom_pad_input_count = 0;
        doom_pad_set_state(DOOM_PAD_LOOKING);
        xEventGroupSetBits(doom_pad_link, DOOM_PAD_FAILED | DOOM_PAD_CLOSED);
        return 0;
    default:
        return 0;
    }
}


// ---- The GATT client: each operation's callback on NimBLE's task, waited for by the pad task ----

static void doom_pad_op_done(int status) {
    doom_pad_op_status = status;
    xSemaphoreGive(doom_pad_op);
}


// The operation started (rc 0) and its result; BLE_HS_ETIMEOUT when no answer came
static int doom_pad_op_wait(int rc) {
    if (rc != 0) {
        return rc;
    }
    if (xSemaphoreTake(doom_pad_op, pdMS_TO_TICKS(DOOM_PAD_OP_MS)) != pdTRUE) {
        return BLE_HS_ETIMEOUT;
    }
    return doom_pad_op_status;
}


static int doom_pad_svc_found(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_svc *svc,
                              void *arg) {
    if (error->status == 0) {
        doom_pad_svc_start = svc->start_handle;
        doom_pad_svc_end = svc->end_handle;
        return 0;
    }
    doom_pad_op_done(error->status == BLE_HS_EDONE ? 0 : error->status);
    return 0;
}


static int doom_pad_chr_found(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr,
                              void *arg) {
    if (error->status == 0) {
        if (doom_pad_chr_count < DOOM_PAD_CHRS_MAX) {
            doom_pad_chrs[doom_pad_chr_count++] = (doom_pad_chr_t) {
                .def_handle = chr->def_handle,
                .val_handle = chr->val_handle,
                .uuid = chr->uuid.u.type == BLE_UUID_TYPE_16 ? ble_uuid_u16(&chr->uuid.u) : 0,
                .properties = chr->properties,
            };
        }
        return 0;
    }
    doom_pad_op_done(error->status == BLE_HS_EDONE ? 0 : error->status);
    return 0;
}


static int doom_pad_dsc_found(uint16_t conn, const struct ble_gatt_error *error, uint16_t chr_val_handle,
                              const struct ble_gatt_dsc *dsc, void *arg) {
    doom_pad_dscs_t *found = arg;
    if (error->status == 0) {
        uint16_t uuid = dsc->uuid.u.type == BLE_UUID_TYPE_16 ? ble_uuid_u16(&dsc->uuid.u) : 0;
        if (uuid == DOOM_PAD_UUID_CCCD) {
            found->cccd = dsc->handle;
        }
        else if (uuid == DOOM_PAD_UUID_REPORT_REF) {
            found->ref = dsc->handle;
        }
        return 0;
    }
    doom_pad_op_done(error->status == BLE_HS_EDONE ? 0 : error->status);
    return 0;
}


static int doom_pad_read_done(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr,
                              void *arg) {
    doom_pad_read_length = 0;
    if (error->status == 0 && attr != NULL) {
        ble_hs_mbuf_to_flat(attr->om, doom_pad_read_value, sizeof(doom_pad_read_value), &doom_pad_read_length);
    }
    doom_pad_op_done(error->status);
    return 0;
}


// A long read's pieces counted and dropped (the report map: its layout is known, but a host is expected to read it)
static int doom_pad_long_read(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr,
                              void *arg) {
    uint32_t *length = arg;
    if (error->status == 0 && attr != NULL) {
        *length += OS_MBUF_PKTLEN(attr->om);
        return 0;
    }
    doom_pad_op_done(error->status == BLE_HS_EDONE ? 0 : error->status);
    return 0;
}


static int doom_pad_write_done(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr,
                               void *arg) {
    doom_pad_op_done(error->status);
    return 0;
}


// The HID service's input reports found and their notifications turned on; the battery read. Returns how many input
// reports are listened to
static int doom_pad_subscribe(uint16_t conn) {
    doom_pad_svc_start = doom_pad_svc_end = 0;
    int rc = doom_pad_op_wait(ble_gattc_disc_svc_by_uuid(conn, BLE_UUID16_DECLARE(DOOM_PAD_UUID_HID),
                                                         doom_pad_svc_found, NULL));
    if (rc != 0 || doom_pad_svc_start == 0) {
        ESP_LOGW(TAG, "No HID service (%d)", rc);
        return 0;
    }
    doom_pad_chr_count = 0;
    rc = doom_pad_op_wait(ble_gattc_disc_all_chrs(conn, doom_pad_svc_start, doom_pad_svc_end, doom_pad_chr_found,
                                                  NULL));
    if (rc != 0) {
        ESP_LOGW(TAG, "The HID service's characteristics: %d", rc);
        return 0;
    }
    for (int i = 0; i < doom_pad_chr_count; i++) {
        doom_pad_chrs[i].end_handle = i + 1 < doom_pad_chr_count ? doom_pad_chrs[i + 1].def_handle - 1
                                                                   : doom_pad_svc_end;
    }
    // The HID information and the report map read first, as every HID host does: the controller keeps blinking in
    // pairing, and stops reporting after its first reports, until they are read
    for (int i = 0; i < doom_pad_chr_count; i++) {
        if (doom_pad_chrs[i].uuid == DOOM_PAD_UUID_REPORT_MAP || doom_pad_chrs[i].uuid == DOOM_PAD_UUID_HID_INFO) {
            uint32_t length = 0;
            rc = doom_pad_op_wait(ble_gattc_read_long(conn, doom_pad_chrs[i].val_handle, 0, doom_pad_long_read,
                                                      &length));
            ESP_LOGI(TAG, "Read %04x: %lu bytes (%d)", doom_pad_chrs[i].uuid, (unsigned long) length, rc);
        }
    }
    doom_pad_input_t inputs[DOOM_PAD_INPUTS_MAX];
    int count = 0;
    for (int i = 0; i < doom_pad_chr_count && count < DOOM_PAD_INPUTS_MAX; i++) {
        const doom_pad_chr_t *chr = &doom_pad_chrs[i];
        if (chr->uuid != DOOM_PAD_UUID_REPORT || !(chr->properties & BLE_GATT_CHR_PROP_NOTIFY) ||
            chr->end_handle <= chr->val_handle) {
            continue;
        }
        doom_pad_dscs_t dscs = {0};
        rc = doom_pad_op_wait(ble_gattc_disc_all_dscs(conn, chr->val_handle, chr->end_handle, doom_pad_dsc_found,
                                                      &dscs));
        if (rc != 0 || dscs.cccd == 0) {
            continue;
        }
        uint8_t id = 0;
        uint8_t type = DOOM_PAD_REPORT_INPUT;
        if (dscs.ref != 0 && doom_pad_op_wait(ble_gattc_read(conn, dscs.ref, doom_pad_read_done, NULL)) == 0 &&
            doom_pad_read_length >= 2) {
            id = doom_pad_read_value[0];
            type = doom_pad_read_value[1];
        }
        if (type != DOOM_PAD_REPORT_INPUT) {
            continue;
        }
        static const uint8_t notify_on[2] = {1, 0};
        rc = doom_pad_op_wait(ble_gattc_write_flat(conn, dscs.cccd, notify_on, sizeof(notify_on),
                                                   doom_pad_write_done, NULL));
        ESP_LOGI(TAG, "Input report %u at %u: notifications %s (%d)", id, chr->val_handle, rc == 0 ? "on" : "refused",
                 rc);
        if (rc == 0) {
            inputs[count++] = (doom_pad_input_t) {.handle = chr->val_handle, .id = id};
        }
    }
    memcpy(doom_pad_inputs, inputs, sizeof(inputs[0]) * count);
    doom_pad_input_count = count;

    // The battery, read once: the HUD has no use for its changes
    doom_pad_svc_start = doom_pad_svc_end = 0;
    if (doom_pad_op_wait(ble_gattc_disc_svc_by_uuid(conn, BLE_UUID16_DECLARE(DOOM_PAD_UUID_BATTERY),
                                                    doom_pad_svc_found, NULL)) == 0 && doom_pad_svc_start != 0) {
        doom_pad_chr_count = 0;
        if (doom_pad_op_wait(ble_gattc_disc_all_chrs(conn, doom_pad_svc_start, doom_pad_svc_end, doom_pad_chr_found,
                                                     NULL)) == 0) {
            for (int i = 0; i < doom_pad_chr_count; i++) {
                if (doom_pad_chrs[i].uuid == DOOM_PAD_UUID_BATTERY_LEVEL &&
                    doom_pad_op_wait(ble_gattc_read(conn, doom_pad_chrs[i].val_handle, doom_pad_read_done, NULL)) ==
                        0 &&
                    doom_pad_read_length >= 1) {
                    taskENTER_CRITICAL(&doom_pad_lock);
                    doom_pad_now.battery = doom_pad_read_value[0];
                    taskEXIT_CRITICAL(&doom_pad_lock);
                }
            }
        }
    }
    return count;
}


// ---- The pad task: look, connect, pair, subscribe, wait until lost, look again ----

static void doom_pad_synced(void) {
    ble_hs_util_ensure_addr(0);
    doom_pad_scan();
}


static void doom_pad_host_task(void *arg) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}


static void doom_pad_name(const ble_addr_t *addr) {
    taskENTER_CRITICAL(&doom_pad_lock);
    doom_pad_now.name[0] = '\0';
    for (int i = 0; i < DOOM_PAD_SEEN_MAX; i++) {
        if (doom_pad_seen[i].count > 0 && memcmp(doom_pad_seen[i].addr, addr->val, 6) == 0) {
            snprintf(doom_pad_now.name, sizeof(doom_pad_now.name), "%s", doom_pad_seen[i].name);
        }
    }
    for (int i = 0; i < 6; i++) {
        doom_pad_now.addr[i] = addr->val[5 - i];
    }
    taskEXIT_CRITICAL(&doom_pad_lock);
}


// One connection to the controller at `addr`, until it is lost
static void doom_pad_connect(const ble_addr_t *addr) {
    uint8_t own_addr_type;
    if (ble_hs_id_infer_auto(0, &own_addr_type) != 0) {
        return;
    }
    xEventGroupClearBits(doom_pad_link, DOOM_PAD_LINKED | DOOM_PAD_ENCRYPTED | DOOM_PAD_FAILED | DOOM_PAD_CLOSED);
    if (ble_gap_connect(own_addr_type, addr, DOOM_PAD_CONNECT_MS, NULL, doom_pad_conn_event, NULL) != 0) {
        return;
    }
    EventBits_t bits = xEventGroupWaitBits(doom_pad_link, DOOM_PAD_LINKED | DOOM_PAD_FAILED, pdFALSE, pdFALSE,
                                           pdMS_TO_TICKS(DOOM_PAD_CONNECT_MS + 1000));
    if (!(bits & DOOM_PAD_LINKED)) {
        ble_gap_conn_cancel();
        return;
    }
    uint16_t conn = (uint16_t) doom_pad_conn;
    bits = xEventGroupWaitBits(doom_pad_link, DOOM_PAD_ENCRYPTED | DOOM_PAD_FAILED, pdFALSE, pdFALSE,
                               pdMS_TO_TICKS(DOOM_PAD_PAIR_MS));
    if ((bits & DOOM_PAD_ENCRYPTED) && !(bits & DOOM_PAD_FAILED) && doom_pad_subscribe(conn) > 0) {
        doom_pad_name(addr);
        doom_pad_set_state(DOOM_PAD_CONNECTED);
        ESP_LOGI(TAG, "Connected");
        struct ble_gap_upd_params params = {
            .itvl_min = DOOM_PAD_ITVL_MIN,
            .itvl_max = DOOM_PAD_ITVL_MAX,
            .latency = 0,
            .supervision_timeout = DOOM_PAD_TIMEOUT_10MS,
        };
        ble_gap_update_params(conn, &params);
    }
    else {
        ESP_LOGW(TAG, "Not paired or no input report: let go");
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    }
    xEventGroupWaitBits(doom_pad_link, DOOM_PAD_CLOSED, pdFALSE, pdFALSE, portMAX_DELAY);
}


static void doom_pad_task(void *arg) {
    for (;;) {
        doom_pad_set_state(DOOM_PAD_LOOKING);
        doom_pad_scan();
        ble_addr_t addr;
        if (xQueueReceive(doom_pad_found, &addr, pdMS_TO_TICKS(DOOM_PAD_RETRY_MS)) != pdTRUE) {
            continue;
        }
        doom_pad_set_state(DOOM_PAD_CONNECTING);
        doom_pad_connect(&addr);
        vTaskDelay(pdMS_TO_TICKS(DOOM_PAD_RETRY_MS));
    }
}


esp_err_t doom_pad_start(void) {
    doom_pad_found = xQueueCreate(1, sizeof(ble_addr_t));
    doom_pad_link = xEventGroupCreate();
    doom_pad_op = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(doom_pad_found != NULL && doom_pad_link != NULL && doom_pad_op != NULL, ESP_ERR_NO_MEM, TAG,
                        "queues");
    ESP_RETURN_ON_ERROR(nimble_port_init(), TAG, "NimBLE");

    ble_hs_cfg.sync_cb = doom_pad_synced;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    // Bonding with Secure Connections; the controller has no keys or screen, so "just works". Both sides' keys kept,
    // so the controller is known again at the next start
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();

    nimble_port_freertos_init(doom_pad_host_task);
    BaseType_t made = xTaskCreatePinnedToCore(doom_pad_task, "doom_pad", DOOM_PAD_TASK_STACK, NULL,
                                              DOOM_PAD_TASK_PRIORITY, NULL, DOOM_PAD_TASK_CORE);
    ESP_RETURN_ON_FALSE(made == pdPASS, ESP_ERR_NO_MEM, TAG, "its task");
    doom_pad_set_state(DOOM_PAD_LOOKING);
    return ESP_OK;
}


void doom_pad_forget(void) {
    ble_store_clear();
    int conn = doom_pad_conn;
    if (conn >= 0) {
        ble_gap_terminate((uint16_t) conn, BLE_ERR_REM_USER_CONN_TERM);
    }
}


int doom_pad_seen_list(doom_pad_seen_t *out, int max) {
    int n = 0;
    taskENTER_CRITICAL(&doom_pad_lock);
    for (int i = 0; i < DOOM_PAD_SEEN_MAX && n < max; i++) {
        if (doom_pad_seen[i].count > 0) {
            out[n++] = doom_pad_seen[i];
        }
    }
    taskEXIT_CRITICAL(&doom_pad_lock);
    return n;
}


void doom_pad_watch(bool on) {
    doom_pad_watching = on;
}


void doom_pad_status(doom_pad_status_t *status) {
    taskENTER_CRITICAL(&doom_pad_lock);
    *status = doom_pad_now;
    taskEXIT_CRITICAL(&doom_pad_lock);
    ble_addr_t peers[DOOM_PAD_BONDS_MAX];
    int count = 0;
    status->bonded = doom_pad_now.state != DOOM_PAD_OFF &&
                     ble_store_util_bonded_peers(peers, &count, DOOM_PAD_BONDS_MAX) == 0 ? count : 0;
}


// ---- Doom's keys, on the game's task ----

static void doom_pad_post(bool down, int code) {
    event_t event = {.type = down ? ev_keydown : ev_keyup, .data1 = code};
    D_PostEvent(&event);
    if (doom_pad_watching) {
        printf("@padkey %s %d\n", down ? "down" : "up", code);
        fflush(stdout);     // whole and at once: the run waits for it
    }
}


// A slot's key changed: the old one let go, the new one pressed
static void doom_pad_hold(doom_pad_slot_t slot, int code) {
    if (doom_pad_held[slot] == code) {
        return;
    }
    if (doom_pad_held[slot] != 0) {
        doom_pad_post(false, doom_pad_held[slot]);
    }
    doom_pad_held[slot] = code;
    if (code != 0) {
        doom_pad_post(true, code);
    }
}


// A button's key, chosen when it is pressed and kept until it is let go, whatever the menu does meanwhile
static void doom_pad_button(doom_pad_slot_t slot, bool pressed, int code_now) {
    if (!pressed) {
        doom_pad_hold(slot, 0);
    }
    else if (doom_pad_held[slot] == 0 && code_now != 0) {
        doom_pad_hold(slot, code_now);
    }
}


// The weapon key for the next (step 1) or the previous (step -1) weapon the player holds, by Doom's slots 1 to 7
static int doom_pad_weapon_key(int step) {
    const player_t *player = &players[consoleplayer];
    static const weapontype_t slots[] = {wp_fist, wp_pistol, wp_shotgun, wp_chaingun, wp_missile, wp_plasma, wp_bfg};
    const int count = sizeof(slots) / sizeof(slots[0]);
    weapontype_t ready = player->pendingweapon != wp_nochange ? player->pendingweapon : player->readyweapon;
    int at = ready == wp_chainsaw ? 0 : ready == wp_supershotgun ? 2 : 0;
    for (int i = 0; i < count; i++) {
        at = slots[i] == ready ? i : at;
    }
    for (int i = 1; i < count; i++) {
        int next = (at + step * i + count) % count;
        bool owned = player->weaponowned[slots[next]] || (next == 0 && player->weaponowned[wp_chainsaw]);
        if (owned) {
            return '1' + next;
        }
    }
    return 0;
}


static float doom_pad_unit(int axis) {
    return (float) axis / 32768.0f;
}


// A stick's axis past its dead zone, scaled to `most`: linearly, or as the square of the push (fine near the centre)
static int doom_pad_curve(int axis, float dead, int most, bool square) {
    float push = doom_pad_unit(axis);
    float size = push < 0 ? -push : push;
    if (size <= dead) {
        return 0;
    }
    float past = (size - dead) / (1.0f - dead);
    past = past > 1.0f ? 1.0f : past;
    int value = (int) ((square ? past * past : past) * most + 0.5f);
    return push < 0 ? -value : value;
}


void doom_pad_tic(void) {
    doom_pad_status_t pad;
    taskENTER_CRITICAL(&doom_pad_lock);
    pad = doom_pad_now;
    taskEXIT_CRITICAL(&doom_pad_lock);

    if (pad.state != doom_pad_state_before) {
        if (pad.state == DOOM_PAD_CONNECTED) {
            players[consoleplayer].message = "Controller connected";
        }
        else if (doom_pad_state_before == DOOM_PAD_CONNECTED) {
            players[consoleplayer].message = "Controller lost";
        }
        doom_pad_state_before = pad.state;
    }

    bool menu = menuactive || messageToPrint;
    bool question = messageToPrint && messageNeedsInput;
    bool hat_up = pad.hat == 8 || pad.hat == 1 || pad.hat == 2;
    bool hat_down = pad.hat >= 4 && pad.hat <= 6;
    bool hat_right = pad.hat >= 2 && pad.hat <= 4;
    bool hat_left = pad.hat >= 6 && pad.hat <= 8;
    float lx = doom_pad_unit(pad.lx);
    float ly = doom_pad_unit(pad.ly);

    int forward = 0;
    int side = 0;
    if (menu) {
        // The left stick or the D-pad moves in the menu
        forward = (hat_up || ly > DOOM_PAD_WALK) ? KEYD_UPARROW : (hat_down || ly < -DOOM_PAD_WALK) ? KEYD_DOWNARROW : 0;
        side = (hat_right || lx > DOOM_PAD_WALK) ? KEYD_RIGHTARROW
                                                 : (hat_left || lx < -DOOM_PAD_WALK) ? KEYD_LEFTARROW : 0;
    }
    else {
        // Forward and back by how far the stick is pushed (the mouse's dy, below); strafing as keys
        side = lx > DOOM_PAD_WALK ? key_straferight : lx < -DOOM_PAD_WALK ? key_strafeleft : 0;
    }
    doom_pad_hold(DOOM_PAD_SLOT_FORWARD, forward);
    doom_pad_hold(DOOM_PAD_SLOT_SIDE, side);
    // Running while the left stick is clicked in: Doom's run key (for strafing), and the walk's top speed doubled
    bool run = !menu && (pad.buttons & DOOM_PAD_BUTTON_LS);
    doom_pad_hold(DOOM_PAD_SLOT_RUN, run ? key_speed : 0);

    uint32_t buttons = pad.buttons;
    doom_pad_button(DOOM_PAD_SLOT_FIRE, !menu && pad.rt > DOOM_PAD_TRIGGER, key_fire);
    doom_pad_button(DOOM_PAD_SLOT_A, buttons & DOOM_PAD_BUTTON_A, question ? 'y' : menu ? KEYD_ENTER : key_use);
    doom_pad_button(DOOM_PAD_SLOT_B, buttons & DOOM_PAD_BUTTON_B, question ? 'n' : menu ? KEYD_BACKSPACE : 0);
    doom_pad_button(DOOM_PAD_SLOT_MENU, buttons & DOOM_PAD_BUTTON_MENU, KEYD_ESCAPE);
    doom_pad_button(DOOM_PAD_SLOT_VIEW, buttons & DOOM_PAD_BUTTON_VIEW, menu ? 0 : key_map);
    // The bumpers pick their weapon as they are pressed
    bool lb_new = (buttons & DOOM_PAD_BUTTON_LB) && !(doom_pad_buttons_before & DOOM_PAD_BUTTON_LB);
    bool rb_new = (buttons & DOOM_PAD_BUTTON_RB) && !(doom_pad_buttons_before & DOOM_PAD_BUTTON_RB);
    doom_pad_button(DOOM_PAD_SLOT_LB, buttons & DOOM_PAD_BUTTON_LB,
                    lb_new && !menu && gamestate == GS_LEVEL ? doom_pad_weapon_key(-1) : 0);
    doom_pad_button(DOOM_PAD_SLOT_RB, buttons & DOOM_PAD_BUTTON_RB,
                    rb_new && !menu && gamestate == GS_LEVEL ? doom_pad_weapon_key(1) : 0);
    doom_pad_buttons_before = buttons;

    // The right stick turns and the left walks as the mouse does (g_game.c): as far as each is pushed
    int turn = menu ? 0 : doom_pad_curve(pad.rx, DOOM_PAD_TURN_DEAD, DOOM_PAD_TURN_MAX, true);
    int move = menu ? 0 : doom_pad_curve(pad.ly, DOOM_PAD_MOVE_DEAD, run ? DOOM_PAD_MOVE_RUN : DOOM_PAD_MOVE_WALK,
                                         false);
    if (turn != 0 || move != 0) {
        event_t event = {.type = ev_mouse, .data1 = 0, .data2 = turn, .data3 = move};
        D_PostEvent(&event);
    }
    taskENTER_CRITICAL(&doom_pad_lock);
    doom_pad_now.turn = turn;
    doom_pad_now.move = move;
    taskEXIT_CRITICAL(&doom_pad_lock);
}
