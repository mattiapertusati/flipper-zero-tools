#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_random.h>
#include <furi_hal_usb.h>
#include <furi_hal_usb_hid.h>
#include <gui/gui.h>
#include <input/input.h>
#include <notification/notification_messages.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    ModeStrong = 0,
    ModeAlnum,
    ModePin,
    ModePhrase,
    ModeCount,
} PassMode;

typedef enum {
    KbIt = 0,
    KbItEnter,
    KbUs,
    KbUsEnter,
    KbModeCount,
} KbMode;

static const char* kModeNames[ModeCount] = {"Forte", "Alfanum", "PIN", "Frase"};
static const char* kKbNames[KbModeCount] = {"IT", "IT+E", "US", "US+E"};
static const uint8_t kLengths[] = {6, 12, 16, 20};
#define LENGTH_COUNT (sizeof(kLengths) / sizeof(kLengths[0]))

// Set anti-ambiguita: esclusi 0, O, 1, l, I
static const char kLower[] = "abcdefghijkmnpqrstuvwxyz";
static const char kUpper[] = "ABCDEFGHJKLMNPQRSTUVWXYZ";
static const char kDigitsSafe[] = "23456789";
static const char kDigitsAll[] = "0123456789";
static const char kSymbols[] = "!@#$%&*()+?=-_";
static const char kAlnumSafe[] =
    "abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
static const char kAllStrong[] =
    "abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789!@#$%&*()+?=-_";

// 64 parole italiane ASCII corte per Passphrase leggibili e universali
static const char* kWords[64] = {
    "alba",  "arco",  "arte",  "aura",  "bacio", "barca", "bosco", "brina",
    "campo", "canto", "carta", "casa",  "cielo", "cima",  "corda", "costa",
    "dado",  "duna",  "eco",   "elmo",  "faro",  "ferro", "fiore", "fiume",
    "foglia","fonte", "fuoco", "gatto", "gemma", "ghiro", "gioco", "globo",
    "isola", "lago",  "lama",  "lampo", "lana",  "legno", "leone", "libro",
    "linea", "lupo",  "mare",  "monte", "muro",  "nave",  "neve",  "nido",
    "nodo",  "notte", "nube",  "onda",  "orso",  "pane",  "parco", "passo",
    "perla", "pino",  "ponte", "porto", "prato", "raggio","roccia","vela",
};

typedef struct {
    FuriMutex* mutex;
    PassMode mode;
    KbMode kb_mode;
    size_t len_idx;
    size_t phrase_words; // 2..4
    char password[40];
    char status[36];
} AppState;

static uint32_t random_uniform(uint32_t upper_bound) {
    uint32_t limit = UINT32_MAX - (UINT32_MAX % upper_bound);
    uint32_t r;
    do {
        r = furi_hal_random_get();
    } while(r >= limit);
    return r % upper_bound;
}

static char random_char(const char* pool) {
    return pool[random_uniform((uint32_t)strlen(pool))];
}

static void generate_password(AppState* state) {
    char buf[40];
    memset(buf, 0, sizeof(buf));

    if(state->mode == ModePhrase) {
        size_t pos = 0;
        uint32_t num = 10 + random_uniform(90); // 10..99
        size_t num_slot = random_uniform((uint32_t)state->phrase_words);

        for(size_t i = 0; i < state->phrase_words; i++) {
            if(i > 0 && pos < sizeof(buf) - 1) buf[pos++] = '-';
            const char* w = kWords[random_uniform(64)];
            size_t wl = strlen(w);
            if(pos + wl < sizeof(buf) - 1) {
                memcpy(buf + pos, w, wl);
                pos += wl;
            }
            if(i == num_slot && pos + 3 < sizeof(buf) - 1) {
                pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos, "-%02u", (unsigned)num);
            }
        }
        buf[pos] = '\0';
    } else {
        size_t len = kLengths[state->len_idx];
        if(state->mode == ModePin) {
            for(size_t i = 0; i < len; i++) {
                buf[i] = random_char(kDigitsAll);
            }
        } else if(state->mode == ModeAlnum) {
            buf[0] = random_char(kLower);
            buf[1] = random_char(kUpper);
            buf[2] = random_char(kDigitsSafe);
            for(size_t i = 3; i < len; i++) {
                buf[i] = random_char(kAlnumSafe);
            }
        } else {
            buf[0] = random_char(kLower);
            buf[1] = random_char(kUpper);
            buf[2] = random_char(kDigitsSafe);
            buf[3] = random_char(kSymbols);
            for(size_t i = 4; i < len; i++) {
                buf[i] = random_char(kAllStrong);
            }
        }

        for(size_t i = len - 1; i > 0; i--) {
            size_t j = random_uniform((uint32_t)(i + 1));
            char tmp = buf[i];
            buf[i] = buf[j];
            buf[j] = tmp;
        }
        buf[len] = '\0';
    }

    furi_mutex_acquire(state->mutex, FuriWaitForever);
    snprintf(state->password, sizeof(state->password), "%s", buf);
    snprintf(state->status, sizeof(state->status), "OK:New | HoldOK:Type | B:KB");
    furi_mutex_release(state->mutex);

    memset(buf, 0, sizeof(buf));
}

static uint16_t char_to_hid(char c, bool is_us) {
    if(c >= 'a' && c <= 'z') return (uint16_t)(HID_KEYBOARD_A + (c - 'a'));
    if(c >= 'A' && c <= 'Z') return (uint16_t)(KEY_MOD_LEFT_SHIFT | (HID_KEYBOARD_A + (c - 'A')));
    if(c >= '1' && c <= '9') return (uint16_t)(HID_KEYBOARD_1 + (c - '1'));
    if(c == '0') return HID_KEYBOARD_0;

    if(is_us) {
        switch(c) {
        case '!': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_1);
        case '@': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_2);
        case '#': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_3);
        case '$': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_4);
        case '%': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_5);
        case '&': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_7);
        case '*': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_8);
        case '(': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_9);
        case ')': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_0);
        case '-': return HID_KEYBOARD_MINUS;
        case '_': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_MINUS);
        case '=': return HID_KEYBOARD_EQUAL_SIGN;
        case '+': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_EQUAL_SIGN);
        case '?': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_SLASH);
        default:  return HID_KEYBOARD_NONE;
        }
    } else {
        // Tastiera italiana QWERTY (con AltGr per @ e #)
        switch(c) {
        case '!': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_1);
        case '$': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_4);
        case '%': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_5);
        case '&': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_6);
        case '(': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_8);
        case ')': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_9);
        case '=': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_0);
        case '?': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_MINUS);
        case '+': return HID_KEYBOARD_CLOSE_BRACKET;
        case '*': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_CLOSE_BRACKET);
        case '@': return (uint16_t)(KEY_MOD_RIGHT_ALT | HID_KEYBOARD_SEMICOLON);
        case '#': return (uint16_t)(KEY_MOD_RIGHT_ALT | HID_KEYBOARD_APOSTROPHE);
        case '-': return HID_KEYBOARD_SLASH;
        case '_': return (uint16_t)(KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_SLASH);
        default:  return HID_KEYBOARD_NONE;
        }
    }
}

static void set_status(AppState* state, const char* text) {
    furi_mutex_acquire(state->mutex, FuriWaitForever);
    snprintf(state->status, sizeof(state->status), "%s", text);
    furi_mutex_release(state->mutex);
}

static void type_current_password(AppState* state, NotificationApp* notifications) {
    if(!furi_hal_hid_is_connected()) {
        set_status(state, "Collega USB al PC!");
        notification_message(notifications, &sequence_blink_red_100);
        return;
    }

    char tmp[40];
    KbMode kb;
    furi_mutex_acquire(state->mutex, FuriWaitForever);
    memcpy(tmp, state->password, sizeof(tmp));
    kb = state->kb_mode;
    furi_mutex_release(state->mutex);

    bool is_us = (kb == KbUs || kb == KbUsEnter);
    bool send_enter = (kb == KbItEnter || kb == KbUsEnter);

    set_status(state, "Digitazione...");
    size_t len = strlen(tmp);
    for(size_t i = 0; i < len; i++) {
        uint16_t key = char_to_hid(tmp[i], is_us);
        if(key != HID_KEYBOARD_NONE) {
            furi_hal_hid_kb_press(key);
            furi_delay_ms(16);
            furi_hal_hid_kb_release_all();
            furi_delay_ms(16);
        }
    }
    if(send_enter) {
        furi_hal_hid_kb_press(HID_KEYBOARD_RETURN);
        furi_delay_ms(16);
        furi_hal_hid_kb_release_all();
    }

    memset(tmp, 0, sizeof(tmp));
    set_status(state, send_enter ? "Digitata + Invio!" : "Digitata via USB!");
    notification_message(notifications, &sequence_single_vibro);
    notification_message(notifications, &sequence_blink_green_100);
}

static void format_grouped_4(const char* src, char* dst, size_t dst_sz) {
    size_t j = 0;
    size_t len = strlen(src);
    for(size_t i = 0; i < len && j + 2 < dst_sz; i++) {
        if(i > 0 && (i % 4) == 0) {
            dst[j++] = ' ';
        }
        dst[j++] = src[i];
    }
    dst[j] = '\0';
}

static void draw_callback(Canvas* canvas, void* ctx) {
    AppState* state = ctx;
    furi_mutex_acquire(state->mutex, FuriWaitForever);

    bool connected = furi_hal_hid_is_connected();

    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 10, "PassForge");

    canvas_set_font(canvas, FontSecondary);
    char top_r[24];
    snprintf(
        top_r, sizeof(top_r), "%s %s", kKbNames[state->kb_mode], connected ? "USB" : "OFF");
    canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, top_r);
    canvas_draw_line(canvas, 0, 12, 127, 12);

    char meta[36];
    if(state->mode == ModePhrase) {
        snprintf(meta, sizeof(meta), "< Frase | %u par >", (unsigned)state->phrase_words);
    } else {
        snprintf(
            meta,
            sizeof(meta),
            "< %s | %u ch >",
            kModeNames[state->mode],
            (unsigned)kLengths[state->len_idx]);
    }
    canvas_draw_str_aligned(canvas, 64, 21, AlignCenter, AlignBottom, meta);

    // Box password con raggruppamento a blocchi di 4 o split pulito su '-'
    canvas_draw_rframe(canvas, 1, 24, 126, 28, 3);
    canvas_set_font(canvas, FontKeyboard);

    char display[52];
    if(state->mode == ModePhrase) {
        snprintf(display, sizeof(display), "%s", state->password);
    } else {
        format_grouped_4(state->password, display, sizeof(display));
    }

    size_t dlen = strlen(display);
    if(dlen <= 17) {
        canvas_draw_str_aligned(canvas, 64, 38, AlignCenter, AlignCenter, display);
    } else {
        size_t split = dlen / 2;
        // Cerca uno spazio o trattino vicino alla meta per spezzare in modo pulito
        for(size_t offset = 0; offset <= 6; offset++) {
            if(split + offset < dlen &&
               (display[split + offset] == ' ' || display[split + offset] == '-')) {
                split = split + offset + (display[split + offset] == '-' ? 1 : 0);
                break;
            }
            if(split > offset &&
               (display[split - offset] == ' ' || display[split - offset] == '-')) {
                split = split - offset + (display[split - offset] == '-' ? 1 : 0);
                break;
            }
        }
        char l1[28];
        char l2[28];
        size_t n1 = split < sizeof(l1) - 1 ? split : sizeof(l1) - 1;
        memcpy(l1, display, n1);
        l1[n1] = '\0';
        const char* p2 = display + split;
        if(*p2 == ' ') p2++;
        snprintf(l2, sizeof(l2), "%.26s", p2);

        canvas_draw_str_aligned(canvas, 64, 32, AlignCenter, AlignCenter, l1);
        canvas_draw_str_aligned(canvas, 64, 44, AlignCenter, AlignCenter, l2);
    }

    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 64, 63, AlignCenter, AlignBottom, state->status);

    furi_mutex_release(state->mutex);
}

static void input_callback(InputEvent* input_event, void* ctx) {
    FuriMessageQueue* queue = ctx;
    furi_message_queue_put(queue, input_event, FuriWaitForever);
}

int32_t pass_forge_app(void* p) {
    UNUSED(p);

    AppState* state = malloc(sizeof(AppState));
    memset(state, 0, sizeof(AppState));
    state->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    state->mode = ModeStrong;
    state->kb_mode = KbIt;
    state->len_idx = 2; // 16 caratteri
    state->phrase_words = 3;
    generate_password(state);

    FuriMessageQueue* queue = furi_message_queue_alloc(8, sizeof(InputEvent));
    ViewPort* view_port = view_port_alloc();
    view_port_draw_callback_set(view_port, draw_callback, state);
    view_port_input_callback_set(view_port, input_callback, queue);

    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, view_port, GuiLayerFullscreen);
    NotificationApp* notifications = furi_record_open(RECORD_NOTIFICATION);

    FuriHalUsbInterface* usb_mode_prev = furi_hal_usb_get_config();
    furi_hal_usb_unlock();
    furi_check(furi_hal_usb_set_config(&usb_hid, NULL) == true);

    InputEvent event;
    bool running = true;

    while(running) {
        if(furi_message_queue_get(queue, &event, 200) == FuriStatusOk) {
            if(event.key == InputKeyBack && event.type == InputTypeLong) {
                running = false;
                continue;
            }

            if(event.type == InputTypeShort) {
                switch(event.key) {
                case InputKeyRight:
                    state->mode = (PassMode)((state->mode + 1) % ModeCount);
                    generate_password(state);
                    break;
                case InputKeyLeft:
                    state->mode = (PassMode)((state->mode + ModeCount - 1) % ModeCount);
                    generate_password(state);
                    break;
                case InputKeyUp:
                    if(state->mode == ModePhrase) {
                        if(state->phrase_words < 4) {
                            state->phrase_words++;
                            generate_password(state);
                        }
                    } else if(state->len_idx + 1 < LENGTH_COUNT) {
                        state->len_idx++;
                        generate_password(state);
                    }
                    break;
                case InputKeyDown:
                    if(state->mode == ModePhrase) {
                        if(state->phrase_words > 2) {
                            state->phrase_words--;
                            generate_password(state);
                        }
                    } else if(state->len_idx > 0) {
                        state->len_idx--;
                        generate_password(state);
                    }
                    break;
                case InputKeyOk:
                    generate_password(state);
                    notification_message(notifications, &sequence_blink_cyan_10);
                    break;
                case InputKeyBack:
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    state->kb_mode = (KbMode)((state->kb_mode + 1) % KbModeCount);
                    snprintf(
                        state->status,
                        sizeof(state->status),
                        "Layout: %s | Hold B:Esci",
                        kKbNames[state->kb_mode]);
                    furi_mutex_release(state->mutex);
                    break;
                default:
                    break;
                }
            } else if(event.key == InputKeyOk && event.type == InputTypeLong) {
                type_current_password(state, notifications);
            }
        }
        view_port_update(view_port);
    }

    furi_hal_hid_kb_release_all();
    furi_hal_usb_set_config(usb_mode_prev, NULL);

    view_port_enabled_set(view_port, false);
    gui_remove_view_port(gui, view_port);
    furi_record_close(RECORD_GUI);
    furi_record_close(RECORD_NOTIFICATION);
    view_port_free(view_port);
    furi_message_queue_free(queue);
    furi_mutex_free(state->mutex);
    memset(state->password, 0, sizeof(state->password));
    free(state);

    return 0;
}
