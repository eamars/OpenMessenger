/*
    The HTTP API (ADR-001, gate 3). Written for the agents that use it: the index says what the unit is and how to
    post, and every refusal says why in a sentence, so an agent can correct itself.
*/
#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_rom_crc.h"

#include "api.h"
#include "app_cfg.h"
#include "clock.h"
#include "message_store.h"
#include "wifi.h"

#define TAG "API"

// A post's body: a text of 2,000 bytes of UTF-8 escaped as JSON is at most 12,000 bytes (\uXXXX for each of its
// bytes); more than this is refused before it is read
#define API_BODY_MAX 16384
#define API_SCREEN_W 128
#define API_SCREEN_H 64
#define API_SCREEN_WHAT 96
// The PNG of a picture with grey: its 8,256 bytes of rows and 76 of chunks, rounded up
#define API_SCREEN_PNG_MAX 8400

static httpd_handle_t api_server;
static api_screen_source_t api_screen_source;


static esp_err_t api_send_json(httpd_req_t *req, const char *status, cJSON *json) {
    char *text = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);
    if (text == NULL) {
        return httpd_resp_send_500(req);
    }
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    esp_err_t err = httpd_resp_sendstr(req, text);
    cJSON_free(text);
    return err;
}


static esp_err_t api_error(httpd_req_t *req, const char *status, const char *why) {
    cJSON *json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "error", why);
    ESP_LOGI(TAG, "%s: %s", status, why);
    return api_send_json(req, status, json);
}


static esp_err_t api_index(httpd_req_t *req) {
    wifi_status_t wifi;
    wifi_get_status(&wifi);
    cJSON *json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "unit", "Open Messenger");
    cJSON_AddStringToObject(json, "what", "A pager on the owner's desk. Post a short message; it plays a hello naming "
                            "you, shows the message for 30 s, then keeps it in a list of the last 64.");
    cJSON_AddStringToObject(json, "version", esp_app_get_description()->version);
    cJSON_AddStringToObject(json, "name", wifi.host);
    cJSON *post = cJSON_AddObjectToObject(json, "post");
    cJSON_AddStringToObject(post, "request", "POST /api/v1/messages, Content-Type: application/json");
    cJSON *body = cJSON_AddObjectToObject(post, "body");
    cJSON_AddStringToObject(body, "from", "who is paging: 1 to 32 bytes of UTF-8, shown bold in the hello");
    cJSON_AddStringToObject(body, "text", "the message: 1 to 2000 bytes of UTF-8 (about 660 Chinese characters); "
                            "a newline is kept; a longer text is refused, never cut");
    cJSON_AddStringToObject(post, "reply", "201 {\"id\": <n>}, or 400 {\"error\": <why>}");
    cJSON_AddStringToObject(post, "example",
                            "curl -X POST http://om-<id>.local/api/v1/messages -H 'Content-Type: application/json' "
                            "-d '{\"from\": \"Claude\", \"text\": \"Build passed.\"}'");
    cJSON *paths = cJSON_AddObjectToObject(json, "paths");
    cJSON_AddStringToObject(paths, "GET /api/v1", "this");
    cJSON_AddStringToObject(paths, "POST /api/v1/messages", "post a message (above)");
    cJSON_AddStringToObject(paths, "GET /api/v1/messages", "the messages kept, newest first");
    cJSON_AddStringToObject(paths, "GET /api/v1/screen", "the screen as a PNG, as the owner sees it; its header "
                            "X-Screen says what it shows");
    cJSON_AddStringToObject(json, "screen", "128 x 64 pixels, one bit; Chinese and English; a character the font "
                            "lacks (an emoji) shows as a box");
    return api_send_json(req, "200 OK", json);
}


static esp_err_t api_post(httpd_req_t *req) {
    if (req->content_len == 0) {
        return api_error(req, "400 Bad Request", "the body is empty: send {\"from\": ..., \"text\": ...} as JSON");
    }
    if (req->content_len > API_BODY_MAX) {
        char why[96];
        snprintf(why, sizeof(why), "the body is %u bytes; at most %d are read: the text is at most 2000 bytes",
                 (unsigned) req->content_len, API_BODY_MAX);
        return api_error(req, "413 Content Too Large", why);
    }
    char *body = heap_caps_malloc(req->content_len + 1, MALLOC_CAP_SPIRAM);
    if (body == NULL) {
        return httpd_resp_send_500(req);
    }
    size_t got = 0;
    while (got < req->content_len) {
        int n = httpd_req_recv(req, body + got, req->content_len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (n <= 0) {
            heap_caps_free(body);
            return ESP_FAIL;
        }
        got += (size_t) n;
    }
    body[got] = '\0';
    cJSON *json = cJSON_ParseWithLength(body, got);
    heap_caps_free(body);
    if (json == NULL || !cJSON_IsObject(json)) {
        cJSON_Delete(json);
        return api_error(req, "400 Bad Request", "the body is not a JSON object: send {\"from\": ..., \"text\": ...}");
    }
    const cJSON *from = cJSON_GetObjectItemCaseSensitive(json, "from");
    const cJSON *text = cJSON_GetObjectItemCaseSensitive(json, "text");
    if (!cJSON_IsString(from) || !cJSON_IsString(text)) {
        cJSON_Delete(json);
        return api_error(req, "400 Bad Request", "\"from\" and \"text\" must both be strings");
    }
    uint32_t id;
    char why[128];
    bool stored = message_store_post(from->valuestring, strlen(from->valuestring), text->valuestring,
                                     strlen(text->valuestring), clock_now(), &id, why, sizeof(why));
    cJSON_Delete(json);
    if (!stored) {
        return api_error(req, "400 Bad Request", why);
    }
    cJSON *reply = cJSON_CreateObject();
    cJSON_AddNumberToObject(reply, "id", id);
    return api_send_json(req, "201 Created", reply);
}


static esp_err_t api_messages(httpd_req_t *req) {
    static message_t message;       // one request at a time: the server has one task
    cJSON *list = cJSON_CreateArray();
    for (size_t idx = 0; message_store_copy(idx, &message); idx += 1) {
        cJSON *item = cJSON_CreateObject();
        cJSON_AddNumberToObject(item, "id", message.id);
        cJSON_AddStringToObject(item, "from", message.from);
        cJSON_AddStringToObject(item, "text", message.text);
        if (message.time != 0) {
            cJSON_AddNumberToObject(item, "time", (double) message.time);
        }
        else {
            cJSON_AddNullToObject(item, "time");
        }
        cJSON_AddBoolToObject(item, "read", message.read);
        cJSON_AddItemToArray(list, item);
    }
    return api_send_json(req, "200 OK", list);
}


static void api_put32(uint8_t *at, uint32_t value) {
    at[0] = (uint8_t) (value >> 24);
    at[1] = (uint8_t) (value >> 16);
    at[2] = (uint8_t) (value >> 8);
    at[3] = (uint8_t) value;
}


// A PNG chunk at `at`: its length, type and data already there; its CRC written. Returns the chunk's whole size
static size_t api_png_chunk(uint8_t *at, size_t data_len) {
    api_put32(at, (uint32_t) data_len);
    api_put32(at + 8 + data_len, esp_rom_crc32_le(0, at + 4, (uint32_t) (4 + data_len)));
    return 12 + data_len;
}


/*
 * The screen as a greyscale PNG, as the glass shows it: bright (ink dark on white) or, the idle clock, negative (ink
 * white on black). One bit a pixel when the picture has no grey, 8 bits when it has. Its pixel data in one stored
 * (uncompressed) deflate block, no compressor needed: 64 rows of a filter byte and 16 bytes (1,088 bytes), or of 128
 * (8,256).
 */
static size_t api_png(const uint8_t *pixels, bool bright, bool grey, uint8_t *out) {
    static const uint8_t signature[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    const size_t stride = grey ? API_SCREEN_W : API_SCREEN_W / 8;
    const size_t raw_len = API_SCREEN_H * (1 + stride);
    size_t at = 0;
    memcpy(out, signature, sizeof(signature));
    at += sizeof(signature);

    uint8_t *ihdr = out + at;
    memcpy(ihdr + 4, "IHDR", 4);
    api_put32(ihdr + 8, API_SCREEN_W);
    api_put32(ihdr + 12, API_SCREEN_H);
    ihdr[16] = grey ? 8 : 1;    // bit depth
    ihdr[17] = 0;               // greyscale
    ihdr[18] = 0;
    ihdr[19] = 0;
    ihdr[20] = 0;
    at += api_png_chunk(ihdr, 13);

    uint8_t *idat = out + at;
    memcpy(idat + 4, "IDAT", 4);
    uint8_t *z = idat + 8;
    size_t zi = 0;
    z[zi++] = 0x78;     // deflate, 32 KB window
    z[zi++] = 0x01;
    z[zi++] = 0x01;     // the last block, stored
    z[zi++] = (uint8_t) (raw_len & 0xff);
    z[zi++] = (uint8_t) (raw_len >> 8);
    z[zi++] = (uint8_t) (~raw_len & 0xff);
    z[zi++] = (uint8_t) ((~raw_len >> 8) & 0xff);
    uint32_t a = 1;
    uint32_t b = 0;
    for (size_t y = 0; y < API_SCREEN_H; y += 1) {
        uint8_t line[1 + API_SCREEN_W];
        const uint8_t *row = pixels + y * API_SCREEN_W;
        memset(line, 0, sizeof(line));     // no filter
        for (size_t x = 0; x < API_SCREEN_W; x += 1) {
            uint8_t shown = bright ? row[x] : (uint8_t) (255 - row[x]);
            if (grey) {
                line[1 + x] = shown;
            }
            else if (shown >= 128) {
                line[1 + x / 8] |= (uint8_t) (0x80u >> (x % 8));
            }
        }
        for (size_t i = 0; i < 1 + stride; i += 1) {
            z[zi++] = line[i];
            a = (a + line[i]) % 65521;
            b = (b + a) % 65521;
        }
    }
    api_put32(z + zi, (b << 16) | a);
    zi += 4;
    at += api_png_chunk(idat, zi);

    uint8_t *iend = out + at;
    memcpy(iend + 4, "IEND", 4);
    at += api_png_chunk(iend, 0);
    return at;
}


static esp_err_t api_screen(httpd_req_t *req) {
    if (api_screen_source == NULL) {
        return api_error(req, "503 Service Unavailable", "the screen is not up yet");
    }
    // In PSRAM, taken once: the server serves one request at a time
    static uint8_t *pixels;
    static uint8_t *png;
    if (pixels == NULL) {
        pixels = heap_caps_malloc(API_SCREEN_W * API_SCREEN_H, MALLOC_CAP_SPIRAM);
        png = heap_caps_malloc(API_SCREEN_PNG_MAX, MALLOC_CAP_SPIRAM);
        if (pixels == NULL || png == NULL) {
            return httpd_resp_send_500(req);
        }
    }
    char what[API_SCREEN_WHAT];
    bool bright = true;
    bool grey = api_screen_source(pixels, what, &bright);
    size_t len = api_png(pixels, bright, grey, png);
    httpd_resp_set_type(req, "image/png");
    httpd_resp_set_hdr(req, "X-Screen", what);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *) png, (ssize_t) len);
}


esp_err_t api_start(void) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = API_TASK_STACK;
    config.lru_purge_enable = true;
    // Ours and, during a set-up, the provisioning's on the same server (it shares this one: one port 80)
    config.max_uri_handlers = 16;
    ESP_RETURN_ON_ERROR(httpd_start(&api_server, &config), TAG, "server");
    static const httpd_uri_t routes[] = {
        {.uri = "/api/v1", .method = HTTP_GET, .handler = api_index},
        {.uri = "/api/v1/", .method = HTTP_GET, .handler = api_index},
        {.uri = "/", .method = HTTP_GET, .handler = api_index},
        {.uri = "/api/v1/messages", .method = HTTP_POST, .handler = api_post},
        {.uri = "/api/v1/messages", .method = HTTP_GET, .handler = api_messages},
        {.uri = "/api/v1/screen", .method = HTTP_GET, .handler = api_screen},
    };
    for (size_t idx = 0; idx < sizeof(routes) / sizeof(routes[0]); idx += 1) {
        ESP_RETURN_ON_ERROR(httpd_register_uri_handler(api_server, &routes[idx]), TAG, "route %s", routes[idx].uri);
    }
    ESP_LOGI(TAG, "on port %d", config.server_port);
    return ESP_OK;
}


void *api_server_handle(void) {
    return &api_server;
}


void api_set_screen_source(api_screen_source_t source) {
    api_screen_source = source;
}
