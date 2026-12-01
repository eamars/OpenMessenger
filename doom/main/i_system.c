/*
    PrBoom's system layer for Doom's firmware (ADR-004): time, sleep, and the two files the engine opens, both read
    where they lie through the cache's map. DOOM1.WAD is the `wad` partition, mapped whole once (the ESP32-S3's data
    window is 32 MB); PRBOOM.WAD, PrBoom's own lumps, is built into the app. Written for this firmware after
    esp32-doom's prboom-esp32-compat/i_system.c (PrBoom's, GPLv2 or later).
*/
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_timer.h"

#include "doom_port.h"

#include "doom_engine.h"
#include "doomdef.h"
#include "doomtype.h"
#include "i_system.h"
#include "lprintf.h"
#include "m_fixed.h"
#include "r_fps.h"

#define TAG "DoomSystem"

// The WAD's partition (partitions.csv): data, subtype 0x41
#define DOOM_WAD_SUBTYPE 0x41
// Handles below 3 are stdin, stdout and stderr to the C library; the engine's start at 3, as esp32-doom's
#define DOOM_FILE_FIRST 3
#define DOOM_FILES 8

typedef struct {
    const uint8_t *base;    // NULL when the handle is free
    size_t size;
    size_t pos;
} doom_file_t;

typedef struct {
    char id[4];
    int32_t lumps;
    int32_t directory;
} doom_wad_header_t;

extern const uint8_t prboom_wad_start[] asm("_binary_prboom_wad_start");
extern const uint8_t prboom_wad_end[] asm("_binary_prboom_wad_end");

static const uint8_t *doom_wad;     // the IWAD, mapped
static size_t doom_wad_size;        // its length by its directory, not the partition's
static doom_file_t doom_files[DOOM_FILES];

int realtime = 0;


esp_err_t doom_wad_map(void) {
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, DOOM_WAD_SUBTYPE, "wad");
    if (part == NULL) {
        ESP_LOGE(TAG, "No `wad` partition: the pager's partition table is older than Doom's");
        return ESP_ERR_NOT_FOUND;
    }
    const void *mapped;
    esp_partition_mmap_handle_t handle;
    esp_err_t err = esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &mapped, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "The WAD's partition not mapped: %s", esp_err_to_name(err));
        return err;
    }
    doom_wad_header_t header;
    memcpy(&header, mapped, sizeof(header));
    size_t end = (size_t) header.directory + (size_t) header.lumps * 16;
    if (memcmp(header.id, "IWAD", 4) != 0 || header.lumps <= 0 || header.directory < (int32_t) sizeof(header) ||
        end > part->size) {
        ESP_LOGE(TAG, "No IWAD in the `wad` partition: scripts\\flash_doom.ps1 -Wad <doom1.wad> writes it");
        return ESP_ERR_NOT_FOUND;
    }
    doom_wad = mapped;
    doom_wad_size = end;
    ESP_LOGI(TAG, "IWAD mapped: %ld lumps, %u bytes", (long) header.lumps, (unsigned) doom_wad_size);
    return ESP_OK;
}


void I_uSleep(unsigned long usecs) {
    TickType_t ticks = pdMS_TO_TICKS((usecs + 999) / 1000);
    vTaskDelay(ticks > 0 ? ticks : 1);
}


static unsigned long doom_ms(void) {
    return (unsigned long) (esp_timer_get_time() / 1000);
}


int I_GetTime_RealTime(void) {
    return (int) (esp_timer_get_time() * TICRATE / 1000000);
}


fixed_t I_GetTimeFrac(void) {
    if (tic_vars.step == 0) {
        return FRACUNIT;
    }
    unsigned long now = doom_ms();
    fixed_t frac = (fixed_t) ((now - tic_vars.start) * FRACUNIT / tic_vars.step);
    if (frac < 0) {
        frac = 0;
    }
    if (frac > FRACUNIT) {
        frac = FRACUNIT;
    }
    return frac;
}


void I_GetTime_SaveMS(void) {
    if (!movement_smooth) {
        return;
    }
    tic_vars.start = doom_ms();
    tic_vars.next = (unsigned int) ((tic_vars.start * tic_vars.msec + 1.0f) / tic_vars.msec);
    tic_vars.step = tic_vars.next - tic_vars.start;
}


unsigned long I_GetRandomTimeSeed(void) {
    return esp_random();
}


const char *I_GetVersionString(char *buf, size_t sz) {
    snprintf(buf, sz, "%s v%s, Open Messenger", PACKAGE, VERSION);
    return buf;
}


const char *I_SigString(char *buf, size_t sz, int signum) {
    snprintf(buf, sz, "signal %d", signum);
    return buf;
}


int I_Open(const char *wad, int flags) {
    const uint8_t *base = NULL;
    size_t size = 0;
    if (strcasecmp(wad, "DOOM1.WAD") == 0) {
        base = doom_wad;
        size = doom_wad_size;
    }
    else if (strcasecmp(wad, "PRBOOM.WAD") == 0) {
        base = prboom_wad_start;
        size = (size_t) (prboom_wad_end - prboom_wad_start);
    }
    if (base == NULL) {
        lprintf(LO_INFO, "I_Open: no %s\n", wad);
        return -1;
    }
    for (int fd = DOOM_FILE_FIRST; fd < DOOM_FILES; fd++) {
        if (doom_files[fd].base == NULL) {
            doom_files[fd] = (doom_file_t) {.base = base, .size = size, .pos = 0};
            return fd;
        }
    }
    lprintf(LO_ERROR, "I_Open: more files open than %d\n", DOOM_FILES - DOOM_FILE_FIRST);
    return -1;
}


static doom_file_t *doom_file(int fd) {
    if (fd < DOOM_FILE_FIRST || fd >= DOOM_FILES || doom_files[fd].base == NULL) {
        I_Error("No file open as %d", fd);
    }
    return &doom_files[fd];
}


int I_Lseek(int fd, off_t offset, int whence) {
    doom_file_t *file = doom_file(fd);
    if (whence == SEEK_SET) {
        file->pos = (size_t) offset;
    }
    else if (whence == SEEK_CUR) {
        file->pos += (size_t) offset;
    }
    else {
        file->pos = file->size + (size_t) offset;
    }
    return (int) file->pos;
}


int I_Filelength(int fd) {
    return (int) doom_file(fd)->size;
}


void I_Close(int fd) {
    doom_file(fd)->base = NULL;
}


void I_Read(int fd, void *buf, size_t sz) {
    doom_file_t *file = doom_file(fd);
    if (file->pos + sz > file->size) {
        I_Error("I_Read: %u bytes at %u, past the end of a file of %u", (unsigned) sz, (unsigned) file->pos,
                (unsigned) file->size);
    }
    memcpy(buf, file->base + file->pos, sz);
    file->pos += sz;
}


// A lump is used where it lies: the whole file is mapped already
void *I_Mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset) {
    doom_file_t *file = doom_file(fd);
    if ((size_t) offset + length > file->size) {
        I_Error("I_Mmap: %u bytes at %u, past the end of a file of %u", (unsigned) length, (unsigned) offset,
                (unsigned) file->size);
    }
    return (void *) (file->base + offset);
}


int I_Munmap(void *addr, size_t length) {
    return 0;
}


const char *I_DoomExeDir(void) {
    return "";
}


// Nothing is searched for: the two files are named where they are opened
char *I_FindFile(const char *wfname, const char *ext) {
    return NULL;
}


void I_SetAffinityMask(void) {
}


void I_SafeExit(int rc) {
    doom_port_leave(rc);
}
