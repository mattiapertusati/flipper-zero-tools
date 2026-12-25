#include <datetime/datetime.h>
#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_rtc.h>
#include <furi_hal_speaker.h>
#include <gui/gui.h>
#include <input/input.h>
#include <lib/subghz/devices/devices.h>
#include <notification/notification_messages.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <storage/storage.h>
#include <string.h>

#define HISTORY_LEN   120
#define DBM_MIN       -105
#define DBM_MAX       -25
#define LOG_DIR       "/ext/apps_data/rf_hunter"
#define LOG_FILE      "/ext/apps_data/rf_hunter/rf_log.txt"
#define BAND_FIXED_N  4
#define BAND_AUTO_IDX 4
#define BAND_TOTAL_N  5

typedef struct {
    uint32_t hz;
    const char* short_lbl;
} FreqPreset;

static const FreqPreset kFreqs[BAND_FIXED_N] = {
    {433920000, "433.92"},
    {868350000, "868.35"},
    {315000000, "315.00"},
    {915000000, "915.00"},
};

typedef enum {
    OutSoundLog = 0,
    OutLogOnly,
    OutSoundOnly,
    OutMute,
    OutModeCount,
} OutputMode;

static const char* kOutNames[OutModeCount] = {"S+L", "LOG", "SND", "MUT"};

typedef struct {
    FuriMutex* mutex;
    size_t band_idx;       // 0..3 fisse, 4 = AUTO SCAN
    size_t active_freq;    // 0..3 effettivamente sintonizzata
    int8_t history[HISTORY_LEN];
    int curr_dbm;
    int peak_dbm;
    int threshold;
    OutputMode out_mode;
    bool paused;
    bool auto_freeze;
    int freeze_countdown;  // >0 sta raccogliendo coda post-picco prima di congelare
    uint32_t log_count;
} AppState;

static int clamp_dbm(int dbm) {
    if(dbm < DBM_MIN) return DBM_MIN;
    if(dbm > DBM_MAX) return DBM_MAX;
    return dbm;
}

static int dbm_to_y(int dbm) {
    int c = clamp_dbm(dbm);
    int h = ((c - DBM_MIN) * 36) / (DBM_MAX - DBM_MIN);
    return 50 - h;
}

static void reset_graph_locked(AppState* state) {
    for(size_t i = 0; i < HISTORY_LEN; i++) {
        state->history[i] = DBM_MIN;
    }
    state->curr_dbm = DBM_MIN;
    state->peak_dbm = DBM_MIN;
    state->freeze_countdown = 0;
}

static void tune_device(const SubGhzDevice* dev, uint32_t hz) {
    subghz_devices_idle(dev);
    subghz_devices_set_frequency(dev, hz);
    subghz_devices_set_rx(dev);
}

static void append_log_entry(Storage* storage, const char* freq_lbl, int peak_dbm, uint32_t dur_ms) {
    DateTime dt;
    furi_hal_rtc_get_datetime(&dt);

    char line[96];
    int len = snprintf(
        line,
        sizeof(line),
        "%04u-%02u-%02u %02u:%02u:%02u | %s MHz | Peak: %d dBm | Dur: %lu ms\n",
        (unsigned)dt.year,
        (unsigned)dt.month,
        (unsigned)dt.day,
        (unsigned)dt.hour,
        (unsigned)dt.minute,
        (unsigned)dt.second,
        freq_lbl,
        peak_dbm,
        (unsigned long)dur_ms);

    if(len <= 0) return;

    File* file = storage_file_alloc(storage);
    if(storage_file_open(file, LOG_FILE, FSAM_WRITE, FSOM_OPEN_APPEND)) {
        storage_file_write(file, line, (size_t)len);
        storage_file_close(file);
    }
    storage_file_free(file);
}

static void draw_callback(Canvas* canvas, void* ctx) {
    AppState* state = ctx;
    furi_mutex_acquire(state->mutex, FuriWaitForever);

    canvas_clear(canvas);

    // Intestazione: banda + modalita output + RSSI
    canvas_set_font(canvas, FontPrimary);
    char left_hdr[16];
    if(state->band_idx == BAND_AUTO_IDX) {
        snprintf(left_hdr, sizeof(left_hdr), "A:%s", kFreqs[state->active_freq].short_lbl);
    } else {
        snprintf(left_hdr, sizeof(left_hdr), "%sM", kFreqs[state->active_freq].short_lbl);
    }
    canvas_draw_str(canvas, 2, 10, left_hdr);

    canvas_set_font(canvas, FontSecondary);
    char top_right[28];
    snprintf(
        top_right,
        sizeof(top_right),
        "%s%s %ddB",
        kOutNames[state->out_mode],
        state->auto_freeze ? " AF" : "",
        state->curr_dbm);
    canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, top_right);

    // Cornice grafico
    canvas_draw_frame(canvas, 3, 13, 122, 39);

    // Linea tratteggiata soglia
    int y_thr = dbm_to_y(state->threshold);
    for(int x = 4; x < 124; x += 4) {
        canvas_draw_dot(canvas, x, y_thr);
        canvas_draw_dot(canvas, x + 1, y_thr);
    }

    // Barre RSSI
    for(size_t i = 0; i < HISTORY_LEN; i++) {
        int y = dbm_to_y(state->history[i]);
        if(y < 50) {
            int x = 4 + (int)i;
            canvas_draw_line(canvas, x, y, x, 50);
        }
    }

    // Badge PAUSA se congelato
    if(state->paused) {
        canvas_set_color(canvas, ColorWhite);
        canvas_draw_box(canvas, 42, 24, 44, 13);
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_frame(canvas, 42, 24, 44, 13);
        canvas_draw_str_aligned(canvas, 64, 33, AlignCenter, AlignBottom, "FREEZE");
    }

    // Footer: picco, soglia e contatore log SD
    char footer[44];
    if(state->paused) {
        snprintf(
            footer,
            sizeof(footer),
            "OK:Riprendi | Pk:%d L:%lu",
            state->peak_dbm,
            (unsigned long)state->log_count);
    } else if(state->curr_dbm >= state->threshold) {
        snprintf(
            footer,
            sizeof(footer),
            "HIT %s! Pk:%d L:%lu",
            kFreqs[state->active_freq].short_lbl,
            state->peak_dbm,
            (unsigned long)state->log_count);
    } else {
        snprintf(
            footer,
            sizeof(footer),
            "Pk:%d Thr:%d L:%lu",
            state->peak_dbm,
            state->threshold,
            (unsigned long)state->log_count);
    }
    canvas_draw_str_aligned(canvas, 64, 63, AlignCenter, AlignBottom, footer);

    furi_mutex_release(state->mutex);
}

static void input_callback(InputEvent* input_event, void* ctx) {
    FuriMessageQueue* queue = ctx;
    furi_message_queue_put(queue, input_event, FuriWaitForever);
}

int32_t rf_hunter_app(void* p) {
    UNUSED(p);

    AppState* state = malloc(sizeof(AppState));
    memset(state, 0, sizeof(AppState));
    state->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    state->band_idx = 0;
    state->active_freq = 0;
    state->threshold = -70;
    state->out_mode = OutSoundLog;
    state->auto_freeze = false;
    reset_graph_locked(state);

    Storage* storage = furi_record_open(RECORD_STORAGE);
    storage_simply_mkdir(storage, "/ext/apps_data");
    storage_simply_mkdir(storage, LOG_DIR);

    FuriMessageQueue* queue = furi_message_queue_alloc(8, sizeof(InputEvent));
    ViewPort* view_port = view_port_alloc();
    view_port_draw_callback_set(view_port, draw_callback, state);
    view_port_input_callback_set(view_port, input_callback, queue);

    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, view_port, GuiLayerFullscreen);
    NotificationApp* notifications = furi_record_open(RECORD_NOTIFICATION);

    // Mantiene acceso lo schermo durante il monitoraggio
    notification_message(notifications, &sequence_display_backlight_enforce_on);

    // Inizializza la radio CC1101 interna via subghz_devices
    subghz_devices_init();
    const SubGhzDevice* radio = subghz_devices_get_by_name("cc1101_int");
    furi_check(radio != NULL);
    subghz_devices_begin(radio);
    subghz_devices_reset(radio);
    subghz_devices_idle(radio);
    subghz_devices_load_preset(radio, FuriHalSubGhzPresetOok650Async, NULL);
    subghz_devices_set_frequency(radio, kFreqs[state->active_freq].hz);
    subghz_devices_set_rx(radio);

    const uint32_t sample_interval = furi_ms_to_ticks(40);
    const uint32_t scan_hop_ticks = furi_ms_to_ticks(120);
    const uint32_t scan_lock_ticks = furi_ms_to_ticks(2000);
    const uint32_t max_event_ticks = furi_ms_to_ticks(5000);

    uint32_t last_sample_tick = furi_get_tick();
    uint32_t last_hop_tick = last_sample_tick;
    uint32_t lock_until_tick = 0;

    // Stato del logger eventi con anti-rimbalzo (4 campioni = 160 ms)
    bool ev_active = false;
    uint32_t ev_start_tick = 0;
    int ev_peak = DBM_MIN;
    size_t ev_freq_idx = 0;
    int ev_quiet_ticks = 0;

    InputEvent event;
    bool running = true;

    while(running) {
        if(furi_message_queue_get(queue, &event, 20) == FuriStatusOk) {
            if(event.key == InputKeyBack && event.type == InputTypeLong) {
                running = false;
                continue;
            }

            if(event.type == InputTypeShort) {
                if(event.key == InputKeyRight || event.key == InputKeyLeft) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    if(event.key == InputKeyRight) {
                        state->band_idx = (state->band_idx + 1) % BAND_TOTAL_N;
                    } else {
                        state->band_idx = (state->band_idx + BAND_TOTAL_N - 1) % BAND_TOTAL_N;
                    }
                    state->active_freq =
                        (state->band_idx == BAND_AUTO_IDX) ? 0 : state->band_idx;
                    state->paused = false;
                    reset_graph_locked(state);
                    uint32_t hz = kFreqs[state->active_freq].hz;
                    furi_mutex_release(state->mutex);

                    ev_active = false;
                    lock_until_tick = 0;
                    last_hop_tick = furi_get_tick();
                    tune_device(radio, hz);
                } else if(event.key == InputKeyUp) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    if(state->threshold + 5 <= -30) state->threshold += 5;
                    furi_mutex_release(state->mutex);
                } else if(event.key == InputKeyDown) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    if(state->threshold - 5 >= -95) state->threshold -= 5;
                    furi_mutex_release(state->mutex);
                } else if(event.key == InputKeyOk) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    state->paused = !state->paused;
                    if(!state->paused) {
                        state->peak_dbm = state->curr_dbm;
                        state->freeze_countdown = 0;
                    }
                    furi_mutex_release(state->mutex);
                } else if(event.key == InputKeyBack) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    state->out_mode = (OutputMode)((state->out_mode + 1) % OutModeCount);
                    furi_mutex_release(state->mutex);
                }
            } else if(event.key == InputKeyOk && event.type == InputTypeLong) {
                furi_mutex_acquire(state->mutex, FuriWaitForever);
                state->auto_freeze = !state->auto_freeze;
                state->freeze_countdown = 0;
                furi_mutex_release(state->mutex);
                notification_message(notifications, &sequence_single_vibro);
            }
            view_port_update(view_port);
        }

        uint32_t now = furi_get_tick();
        if((now - last_sample_tick) < sample_interval) {
            continue;
        }
        last_sample_tick = now;

        furi_mutex_acquire(state->mutex, FuriWaitForever);
        bool is_paused = state->paused;
        bool is_auto = (state->band_idx == BAND_AUTO_IDX);
        size_t cur_freq = state->active_freq;
        int thr = state->threshold;
        OutputMode om = state->out_mode;
        bool af = state->auto_freeze;
        furi_mutex_release(state->mutex);

        if(is_paused) continue;

        // Scansione automatica multi-banda se non agganciata a un segnale
        if(is_auto && (now >= lock_until_tick) && ((now - last_hop_tick) >= scan_hop_ticks)) {
            cur_freq = (cur_freq + 1) % BAND_FIXED_N;
            tune_device(radio, kFreqs[cur_freq].hz);
            last_hop_tick = now;
            furi_mutex_acquire(state->mutex, FuriWaitForever);
            state->active_freq = cur_freq;
            furi_mutex_release(state->mutex);
            continue; // Lascia 40 ms al CC1101 per stabilizzare l'RSSI sulla nuova banda
        }

        int rssi_dbm = (int)subghz_devices_get_rssi(radio);
        int clamped = clamp_dbm(rssi_dbm);
        bool hit = (rssi_dbm >= thr);

        if(hit && is_auto) {
            lock_until_tick = now + scan_lock_ticks;
        }

        // Gestione stato evento per salvataggio pulito su microSD
        bool log_enabled = (om == OutSoundLog || om == OutLogOnly);
        bool sound_enabled = (om == OutSoundLog || om == OutSoundOnly);

        if(hit) {
            if(!ev_active) {
                ev_active = true;
                ev_start_tick = now;
                ev_peak = rssi_dbm;
                ev_freq_idx = cur_freq;
            } else if(rssi_dbm > ev_peak) {
                ev_peak = rssi_dbm;
            }
            ev_quiet_ticks = 0;

            if(log_enabled && (now - ev_start_tick) >= max_event_ticks) {
                uint32_t dur_ms = ((now - ev_start_tick) * 1000) / furi_kernel_get_tick_frequency();
                append_log_entry(storage, kFreqs[ev_freq_idx].short_lbl, ev_peak, dur_ms);
                furi_mutex_acquire(state->mutex, FuriWaitForever);
                state->log_count++;
                furi_mutex_release(state->mutex);
                ev_start_tick = now;
                ev_peak = rssi_dbm;
            }
        } else if(ev_active) {
            ev_quiet_ticks++;
            if(ev_quiet_ticks >= 4) {
                if(log_enabled) {
                    uint32_t ticks = (now - ev_start_tick);
                    uint32_t dur_ms = (ticks * 1000) / furi_kernel_get_tick_frequency();
                    if(dur_ms > 160) dur_ms -= 160;
                    if(dur_ms < 40) dur_ms = 40;
                    append_log_entry(storage, kFreqs[ev_freq_idx].short_lbl, ev_peak, dur_ms);
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    state->log_count++;
                    furi_mutex_release(state->mutex);
                }
                ev_active = false;
            }
        }

        // Aggiorna grafico + Auto-Freeze
        furi_mutex_acquire(state->mutex, FuriWaitForever);
        memmove(&state->history[0], &state->history[1], HISTORY_LEN - 1);
        state->history[HISTORY_LEN - 1] = (int8_t)clamped;
        state->curr_dbm = rssi_dbm;
        if(rssi_dbm > state->peak_dbm) {
            state->peak_dbm = rssi_dbm;
        }
        if(af && hit && state->freeze_countdown == 0) {
            state->freeze_countdown = 20; // Cattura 20 campioni dopo il trigger e poi congela
        }
        if(state->freeze_countdown > 0) {
            state->freeze_countdown--;
            if(state->freeze_countdown == 0) {
                state->paused = true;
            }
        }
        furi_mutex_release(state->mutex);

        // Feedback LED + Geiger
        if(hit) {
            notification_message(notifications, &sequence_blink_cyan_10);
            if(sound_enabled && furi_hal_speaker_acquire(15)) {
                float tone = 700.0f + (float)(rssi_dbm - thr) * 45.0f;
                if(tone < 700.0f) tone = 700.0f;
                if(tone > 2600.0f) tone = 2600.0f;
                furi_hal_speaker_start(tone, 0.45f);
                furi_delay_ms(14);
                furi_hal_speaker_stop();
                furi_hal_speaker_release();
            }
        }

        view_port_update(view_port);
    }

    // Salva eventuale evento ancora aperto alla chiusura
    if(ev_active && (state->out_mode == OutSoundLog || state->out_mode == OutLogOnly)) {
        uint32_t dur_ms =
            ((furi_get_tick() - ev_start_tick) * 1000) / furi_kernel_get_tick_frequency();
        append_log_entry(storage, kFreqs[ev_freq_idx].short_lbl, ev_peak, dur_ms);
    }

    // Spegne radio e ripristina retroilluminazione automatica
    subghz_devices_idle(radio);
    subghz_devices_sleep(radio);
    subghz_devices_end(radio);
    subghz_devices_deinit();

    notification_message(notifications, &sequence_display_backlight_enforce_auto);

    view_port_enabled_set(view_port, false);
    gui_remove_view_port(gui, view_port);
    furi_record_close(RECORD_GUI);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_STORAGE);
    view_port_free(view_port);
    furi_message_queue_free(queue);
    furi_mutex_free(state->mutex);
    free(state);

    return 0;
}
