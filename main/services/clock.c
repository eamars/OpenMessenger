#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"

#include "clock.h"

#define TAG "Clock"

// New Zealand: NZST, UTC+12; NZDT, UTC+13, from the last Sunday of September at 02:00 to the first Sunday of April
// at 03:00
#define CLOCK_TZ "NZST-12NZDT,M9.5.0,M4.1.0/3"
// A clock before this has not been set (the chip starts at 1970)
#define CLOCK_SET_AFTER 1735689600          // 2025-01-01


static void clock_synced(struct timeval *tv) {
    ESP_LOGI(TAG, "set by SNTP");
}


// SNTP (re)started each time the unit has a new address: started before the network was up, it never set the clock
// in two minutes on the network (gate 3, 2026-11-23), though NTP answered this PC on the same network
static void clock_on_address(void *arg, esp_event_base_t base, int32_t id, void *data) {
    esp_err_t err = esp_netif_sntp_start();
    ESP_LOGI(TAG, "SNTP started: %s", esp_err_to_name(err));
}


esp_err_t clock_start(void) {
    setenv("TZ", CLOCK_TZ, 1);
    tzset();
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    config.sync_cb = clock_synced;
    config.start = false;
    ESP_RETURN_ON_ERROR(esp_netif_sntp_init(&config), TAG, "SNTP");
    return esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, clock_on_address, NULL);
}


void clock_describe(char *out, size_t size) {
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    char text[32];
    strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%S%z", &local);
    unsigned int reach = 0;
    esp_err_t err = esp_netif_sntp_reachability(0, &reach);
    snprintf(out, size, "set=%d local=%s reach=%s", clock_now() != 0 ? 1 : 0, text,
             err == ESP_OK ? (reach ? "yes" : "no") : "stopped");
}


int64_t clock_now(void) {
    time_t now = time(NULL);
    return now >= CLOCK_SET_AFTER ? (int64_t) now : 0;
}


void clock_format(int64_t time_s, char *out, size_t size) {
    out[0] = '\0';
    int64_t now_s = clock_now();
    if (time_s == 0 || now_s == 0) {
        return;
    }
    time_t then = (time_t) time_s;
    time_t now = (time_t) now_s;
    struct tm at;
    struct tm today;
    localtime_r(&then, &at);
    localtime_r(&now, &today);
    // Days apart by the calendar, not by 24 hours: yesterday evening is a day ago at breakfast
    struct tm day_at = at;
    struct tm day_today = today;
    day_at.tm_hour = day_today.tm_hour = 12;
    day_at.tm_min = day_today.tm_min = 0;
    day_at.tm_sec = day_today.tm_sec = 0;
    double days = difftime(mktime(&day_today), mktime(&day_at)) / 86400.0;
    if (days < 0.5 && days > -0.5) {
        strftime(out, size, "%H:%M", &at);
    }
    else if (days > 0 && days < 6.5) {
        strftime(out, size, "%a", &at);
    }
    else {
        strftime(out, size, "%e %b", &at);
        if (out[0] == ' ') {
            memmove(out, out + 1, strlen(out));
        }
    }
}
