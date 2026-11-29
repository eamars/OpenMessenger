/*
    Wi-Fi (ADR-001, gate 3), after the Open Weapon Mount Computer's services/wifi.c and wifi_provision.c, without its
    expiry and its switch: a pager is always on its network.

    One task owns the radio: the system's events and the requests (a new set-up, a reconnect) are queued to it, so
    nothing else calls esp_wifi_* or the provisioning manager. With no network stored, the provisioning manager runs
    SoftAP provisioning, security 1 with a random numeric PoP made for each set-up; the ESP SoftAP Prov app sends the
    owner's network, the manager joins it and stores it. With one stored, the station joins it, and joins again three
    seconds after it is lost, for as long as it takes.
*/
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/timers.h"

#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "mdns.h"
#include "network_provisioning/manager.h"
#include "network_provisioning/scheme_softap.h"

#include "app_cfg.h"
#include "unit_id.h"
#include "wifi.h"

#define TAG "WiFi"

#define WIFI_RECONNECT_MS 3000
#define WIFI_QUEUE_LENGTH 16

typedef enum {
    WIFI_REQ_SYS_EVENT = 0,
    WIFI_REQ_SETUP,
    WIFI_REQ_RECONNECT,
} wifi_req_type_t;

typedef struct {
    wifi_req_type_t type;
    esp_event_base_t base;
    int32_t id;
    uint8_t reason;                 // WIFI_EVENT_STA_DISCONNECTED's, or NETWORK_PROV_WIFI_CRED_FAIL's
    char network[33];               // NETWORK_PROV_WIFI_CRED_RECV's
} wifi_req_t;

static QueueHandle_t wifi_queue;
static SemaphoreHandle_t wifi_lock;
static TimerHandle_t wifi_reconnect_timer;
static esp_netif_t *wifi_sta_netif;
static wifi_status_t wifi_status;
static wifi_listener_t wifi_listener;
static bool wifi_provisioned;
static bool wifi_prov_active;       // the provisioning manager initialised
static bool wifi_mdns_started;
static void *wifi_httpd;              // the API's server, shared with the set-up


const char *wifi_state_name(wifi_state_t state) {
    static const char *const names[] = {"starting", "setup", "setup_failed", "connecting", "joined", "lost"};
    return (unsigned) state < sizeof(names) / sizeof(names[0]) ? names[state] : "?";
}


static void wifi_set_state(wifi_state_t state) {
    xSemaphoreTake(wifi_lock, portMAX_DELAY);
    bool changed = wifi_status.state != state;
    wifi_status.state = state;
    if (state != WIFI_JOINED) {
        wifi_status.address[0] = '\0';
    }
    xSemaphoreGive(wifi_lock);
    if (changed) {
        ESP_LOGI(TAG, "%s", wifi_state_name(state));
    }
    if (wifi_listener != NULL) {
        wifi_listener();
    }
}


static void wifi_set_network(const char *network) {
    xSemaphoreTake(wifi_lock, portMAX_DELAY);
    strlcpy(wifi_status.network, network, sizeof(wifi_status.network));
    xSemaphoreGive(wifi_lock);
}


static void wifi_mdns_start(void) {
    if (wifi_mdns_started) {
        return;
    }
    char host[sizeof(wifi_status.host)];
    strlcpy(host, wifi_status.host, sizeof(host));
    char *dot = strchr(host, '.');
    if (dot != NULL) {
        *dot = '\0';
    }
    esp_err_t err = mdns_init();
    if (err == ESP_OK) {
        err = mdns_hostname_set(host);
    }
    if (err == ESP_OK) {
        mdns_instance_name_set("Open Messenger");
        err = mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "mDNS: %s", esp_err_to_name(err));
        return;
    }
    wifi_mdns_started = true;
    ESP_LOGI(TAG, "mDNS: %s", wifi_status.host);
}


static esp_err_t wifi_prov_init(void) {
    if (wifi_prov_active) {
        return ESP_OK;
    }
    network_prov_mgr_config_t config = {
        .network_prov_wifi_conn_cfg = {
            .wifi_conn_attempts = 5,
        },
        .scheme = network_prov_scheme_softap,
        .scheme_event_handler = NETWORK_PROV_EVENT_HANDLER_NONE,
    };
    esp_err_t err = network_prov_mgr_init(config);
    wifi_prov_active = err == ESP_OK;
    return err;
}


static void wifi_prov_deinit(void) {
    if (wifi_prov_active) {
        network_prov_mgr_deinit();
        wifi_prov_active = false;
    }
}


// The set-up: a new PoP, the unit's own network up, the app awaited. The PoP is shown only once the manager has it
static esp_err_t wifi_setup_start(void) {
    char pop[sizeof(wifi_status.pop)];
    for (size_t i = 0; i < sizeof(pop) - 1; i += 1) {
        pop[i] = (char) ('0' + esp_random() % 10);
    }
    pop[sizeof(pop) - 1] = '\0';
    ESP_RETURN_ON_ERROR(wifi_prov_init(), TAG, "provisioning manager");
    if (wifi_httpd != NULL) {
        network_prov_scheme_softap_set_httpd_handle(wifi_httpd);
    }
    ESP_RETURN_ON_ERROR(network_prov_mgr_start_provisioning(NETWORK_PROV_SECURITY_1, pop, wifi_status.setup_name,
                                                            NULL), TAG, "provisioning");
    xSemaphoreTake(wifi_lock, portMAX_DELAY);
    memcpy(wifi_status.pop, pop, sizeof(pop));
    wifi_status.network[0] = '\0';
    xSemaphoreGive(wifi_lock);
    wifi_provisioned = false;
    wifi_set_state(WIFI_SETUP);
    return ESP_OK;
}


static void wifi_bring_up(void) {
    ESP_ERROR_CHECK(wifi_prov_init());
    bool provisioned = false;
    ESP_ERROR_CHECK(network_prov_mgr_is_wifi_provisioned(&provisioned));
    if (!provisioned) {
        ESP_ERROR_CHECK(wifi_setup_start());
        return;
    }
    wifi_prov_deinit();
    wifi_provisioned = true;
    wifi_config_t config;
    if (esp_wifi_get_config(WIFI_IF_STA, &config) == ESP_OK) {
        char network[33];
        memcpy(network, config.sta.ssid, 32);
        network[32] = '\0';
        wifi_set_network(network);
    }
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    wifi_set_state(WIFI_CONNECTING);
    ESP_ERROR_CHECK(esp_wifi_start());
}


// Forget the network and set up again
static void wifi_setup_again(void) {
    xTimerStop(wifi_reconnect_timer, 0);
    if (wifi_status.state == WIFI_SETUP || wifi_status.state == WIFI_SETUP_FAILED) {
        return;             // already waiting for the app
    }
    esp_wifi_stop();
    esp_err_t err = wifi_prov_init();
    if (err == ESP_OK) {
        err = network_prov_mgr_reset_wifi_provisioning();
    }
    if (err == ESP_OK) {
        err = wifi_setup_start();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "a new set-up failed (%s); joining the stored network again", esp_err_to_name(err));
        wifi_prov_deinit();
        esp_wifi_set_mode(WIFI_MODE_STA);
        esp_wifi_start();
        wifi_set_state(WIFI_CONNECTING);
    }
}


static void wifi_take_event(const wifi_req_t *req) {
    if (req->base == WIFI_EVENT) {
        if (req->id == WIFI_EVENT_STA_START && wifi_provisioned) {
            esp_wifi_connect();
        }
        else if (req->id == WIFI_EVENT_STA_DISCONNECTED) {
            // Its own stops are "station left"; while being set up, the manager makes its own attempts (logged: a
            // set-up's first join failed once for the owner, 2026-11-23, and these say why)
            if (req->reason == WIFI_REASON_ASSOC_LEAVE) {
                return;
            }
            if (!wifi_provisioned) {
                ESP_LOGI(TAG, "set-up: a join attempt ended, reason %u", req->reason);
                return;
            }
            ESP_LOGI(TAG, "disconnected, reason %u; joining again in %d s", req->reason, WIFI_RECONNECT_MS / 1000);
            wifi_set_state(WIFI_LOST);
            xTimerStart(wifi_reconnect_timer, 0);
        }
    }
    else if (req->base == IP_EVENT && req->id == IP_EVENT_STA_GOT_IP) {
        wifi_provisioned = true;
        wifi_mdns_start();
        esp_netif_ip_info_t info = {0};
        esp_netif_get_ip_info(wifi_sta_netif, &info);
        // The state and its address together, then one word to the listener
        xSemaphoreTake(wifi_lock, portMAX_DELAY);
        wifi_status.state = WIFI_JOINED;
        snprintf(wifi_status.address, sizeof(wifi_status.address), IPSTR, IP2STR(&info.ip));
        xSemaphoreGive(wifi_lock);
        ESP_LOGI(TAG, "joined %s as %s", wifi_status.network, wifi_status.address);
        if (wifi_listener != NULL) {
            wifi_listener();
        }
    }
    else if (req->base == NETWORK_PROV_EVENT) {
        switch (req->id) {
            case NETWORK_PROV_WIFI_CRED_RECV:
                ESP_LOGI(TAG, "set-up: the app sent the network %s", req->network);
                wifi_set_network(req->network);
                wifi_set_state(WIFI_CONNECTING);
                break;
            case NETWORK_PROV_WIFI_CRED_FAIL:
                ESP_LOGW(TAG, "set-up: %s could not be joined: %s", wifi_status.network,
                         req->reason == NETWORK_PROV_WIFI_STA_AUTH_ERROR ? "the password was refused"
                                                                          : "the network was not found");
                network_prov_mgr_reset_wifi_sm_state_on_failure();
                wifi_set_state(WIFI_SETUP_FAILED);
                break;
            case NETWORK_PROV_WIFI_CRED_SUCCESS:
                ESP_LOGI(TAG, "set-up: done");
                wifi_provisioned = true;
                break;
            case NETWORK_PROV_END:
                wifi_prov_deinit();
                break;
            default:
                break;
        }
    }
}


static void wifi_task(void *arg) {
    wifi_bring_up();
    while (true) {
        wifi_req_t req;
        if (xQueueReceive(wifi_queue, &req, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        switch (req.type) {
            case WIFI_REQ_SYS_EVENT:
                wifi_take_event(&req);
                break;
            case WIFI_REQ_SETUP:
                wifi_setup_again();
                break;
            case WIFI_REQ_RECONNECT:
                if (wifi_status.state == WIFI_LOST) {
                    wifi_set_state(WIFI_CONNECTING);
                    esp_wifi_connect();
                }
                break;
            default:
                break;
        }
    }
}


// The system's events, handed to the task: the event loop's task never touches the radio itself
static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data) {
    wifi_req_t req = {.type = WIFI_REQ_SYS_EVENT, .base = base, .id = id};
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        req.reason = ((wifi_event_sta_disconnected_t *) data)->reason;
    }
    else if (base == NETWORK_PROV_EVENT && id == NETWORK_PROV_WIFI_CRED_FAIL) {
        req.reason = (uint8_t) *(const network_prov_wifi_sta_fail_reason_t *) data;
    }
    else if (base == NETWORK_PROV_EVENT && id == NETWORK_PROV_WIFI_CRED_RECV) {
        const wifi_sta_config_t *sta = (const wifi_sta_config_t *) data;
        memcpy(req.network, sta->ssid, 32);
        req.network[32] = '\0';
    }
    else if (base == WIFI_EVENT && id != WIFI_EVENT_STA_START) {
        return;
    }
    if (xQueueSend(wifi_queue, &req, 0) != pdTRUE) {
        ESP_LOGW(TAG, "queue full: an event lost");
    }
}


static void wifi_reconnect_cb(TimerHandle_t timer) {
    wifi_req_t req = {.type = WIFI_REQ_RECONNECT};
    xQueueSend(wifi_queue, &req, 0);
}


esp_err_t wifi_init(void) {
    char id[UNIT_ID_SIZE];
    unit_id(id);
    snprintf(wifi_status.host, sizeof(wifi_status.host), "om-%s.local", id);
    snprintf(wifi_status.setup_name, sizeof(wifi_status.setup_name), "PROV_%s", id);
    wifi_status.state = WIFI_STARTING;

    wifi_lock = xSemaphoreCreateMutex();
    wifi_queue = xQueueCreate(WIFI_QUEUE_LENGTH, sizeof(wifi_req_t));
    wifi_reconnect_timer = xTimerCreate("wifi_retry", pdMS_TO_TICKS(WIFI_RECONNECT_MS), pdFALSE, NULL,
                                        wifi_reconnect_cb);
    ESP_RETURN_ON_FALSE(wifi_lock && wifi_queue && wifi_reconnect_timer, ESP_ERR_NO_MEM, TAG, "memory");
    // The network's stack: the API's server needs it before the radio starts
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    return ESP_OK;
}


esp_err_t wifi_start(void) {
    ESP_RETURN_ON_FALSE(wifi_lock != NULL, ESP_ERR_INVALID_STATE, TAG, "wifi_init() first");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL), TAG,
                        "events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL), TAG,
                        "events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(NETWORK_PROV_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL),
                        TAG, "events");
    wifi_sta_netif = esp_netif_create_default_wifi_sta();
    char hostname[sizeof(wifi_status.host)];
    strlcpy(hostname, wifi_status.host, sizeof(hostname));
    *strchr(hostname, '.') = '\0';
    esp_netif_set_hostname(wifi_sta_netif, hostname);       // what the router lists
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&config), TAG, "Wi-Fi");
    ESP_LOGI(TAG, "%s, set up as %s", wifi_status.host, wifi_status.setup_name);

    BaseType_t made = xTaskCreate(wifi_task, "wifi", WIFI_TASK_STACK, NULL, WIFI_TASK_PRIORITY, NULL);
    ESP_RETURN_ON_FALSE(made == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    return ESP_OK;
}


void wifi_get_status(wifi_status_t *status) {
    xSemaphoreTake(wifi_lock, portMAX_DELAY);
    *status = wifi_status;
    xSemaphoreGive(wifi_lock);
}


bool wifi_is_joined(void) {
    return wifi_status.state == WIFI_JOINED;
}


int wifi_signal(void) {
    wifi_ap_record_t ap;
    if (!wifi_is_joined() || esp_wifi_sta_get_ap_info(&ap) != ESP_OK) {
        return 0;
    }
    return ap.rssi;
}


void wifi_request_setup(void) {
    wifi_req_t req = {.type = WIFI_REQ_SETUP};
    xQueueSend(wifi_queue, &req, pdMS_TO_TICKS(100));
}


void wifi_set_httpd(void *handle) {
    wifi_httpd = handle;
}


void wifi_set_listener(wifi_listener_t listener) {
    wifi_listener = listener;
}
