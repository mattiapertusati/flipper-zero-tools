#include <ctype.h>
#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_usb.h>
#include <furi_hal_usb_hid.h>
#include <gui/gui.h>
#include <input/input.h>
#include <notification/notification_messages.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <storage/storage.h>
#include <string.h>

#define MACRO_DIR  "/ext/apps_data/desk_macro"
#define MACRO_FILE "/ext/apps_data/desk_macro/macros.txt"

typedef enum {
    ActNone = 0,
    ActConsumer,
    ActKeyboard,
} ActionKind;

typedef enum {
    SlotUp = 0,
    SlotDown,
    SlotLeft,
    SlotRight,
    SlotOk,
    SlotHold,
    SlotCount,
} MacroSlot;

typedef struct {
    char label[10];
    ActionKind kind;
    uint16_t code;
    bool repeatable;
} MacroAction;

typedef struct {
    char name[12];
    MacroAction slots[SlotCount];
} MacroProfile;

typedef struct {
    FuriMutex* mutex;
    MacroProfile profiles[4];
    size_t profile_idx;
    bool sd_loaded;
    char last_action[36];
} AppState;

static const char kDefaultMacroFile[] =
    "# Desk Macro Deck v2.0 - Profilo Custom\n"
    "# Sintassi: SLOT=ETICHETTA|COMBO\n"
    "# Slot: UP, DOWN, LEFT, RIGHT, OK, HOLD\n"
    "# Modificatori: CTRL, SHIFT, ALT, GUI, ALTGR\n"
    "# Tasti: A-Z, 0-9, F1-F12, TAB, ENTER, ESC, SPACE, DEL, UP, DOWN, LEFT, RIGHT\n"
    "# Media: VOL+, VOL-, MUTE, PLAY, NEXT, PREV\n"
    "UP=NewTab|CTRL+T\n"
    "DOWN=ClsTab|CTRL+W\n"
    "LEFT=TabPrv|CTRL+SHIFT+TAB\n"
    "RIGHT=TabNxt|CTRL+TAB\n"
    "OK=Find|CTRL+F\n"
    "HOLD=Lock|GUI+L\n";

static bool str_eq_ci(const char* a, const char* b) {
    while(*a && *b) {
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static void trim_spaces(char* s) {
    size_t len = strlen(s);
    while(len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' ||
                      s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    char* start = s;
    while(*start == ' ' || *start == '\t') start++;
    if(start != s) memmove(s, start, strlen(start) + 1);
}

static bool parse_combo(const char* combo_in, ActionKind* kind, uint16_t* code, bool* repeatable) {
    char buf[48];
    snprintf(buf, sizeof(buf), "%s", combo_in);
    trim_spaces(buf);

    *repeatable = false;
    if(str_eq_ci(buf, "VOL+")) {
        *kind = ActConsumer;
        *code = HID_CONSUMER_VOLUME_INCREMENT;
        *repeatable = true;
        return true;
    }
    if(str_eq_ci(buf, "VOL-")) {
        *kind = ActConsumer;
        *code = HID_CONSUMER_VOLUME_DECREMENT;
        *repeatable = true;
        return true;
    }
    if(str_eq_ci(buf, "MUTE")) {
        *kind = ActConsumer;
        *code = HID_CONSUMER_MUTE;
        return true;
    }
    if(str_eq_ci(buf, "PLAY")) {
        *kind = ActConsumer;
        *code = HID_CONSUMER_PLAY_PAUSE;
        return true;
    }
    if(str_eq_ci(buf, "NEXT")) {
        *kind = ActConsumer;
        *code = HID_CONSUMER_SCAN_NEXT_TRACK;
        return true;
    }
    if(str_eq_ci(buf, "PREV")) {
        *kind = ActConsumer;
        *code = HID_CONSUMER_SCAN_PREVIOUS_TRACK;
        return true;
    }

    uint16_t mods = 0;
    uint16_t key = HID_KEYBOARD_NONE;
    char* p = buf;

    while(*p) {
        char* plus = strchr(p, '+');
        if(plus) *plus = '\0';
        trim_spaces(p);

        if(str_eq_ci(p, "CTRL")) {
            mods |= KEY_MOD_LEFT_CTRL;
        } else if(str_eq_ci(p, "SHIFT")) {
            mods |= KEY_MOD_LEFT_SHIFT;
        } else if(str_eq_ci(p, "ALT")) {
            mods |= KEY_MOD_LEFT_ALT;
        } else if(str_eq_ci(p, "ALTGR")) {
            mods |= KEY_MOD_RIGHT_ALT;
        } else if(str_eq_ci(p, "GUI") || str_eq_ci(p, "WIN") || str_eq_ci(p, "CMD")) {
            mods |= KEY_MOD_LEFT_GUI;
        } else if(strlen(p) == 1 && isalpha((unsigned char)p[0])) {
            key = (uint16_t)(HID_KEYBOARD_A + (toupper((unsigned char)p[0]) - 'A'));
        } else if(strlen(p) == 1 && isdigit((unsigned char)p[0])) {
            key = (p[0] == '0') ? HID_KEYBOARD_0 : (uint16_t)(HID_KEYBOARD_1 + (p[0] - '1'));
        } else if((p[0] == 'F' || p[0] == 'f') && isdigit((unsigned char)p[1])) {
            int fnum = atoi(p + 1);
            if(fnum >= 1 && fnum <= 12) {
                key = (uint16_t)(HID_KEYBOARD_F1 + (fnum - 1));
            }
        } else if(str_eq_ci(p, "TAB")) {
            key = HID_KEYBOARD_TAB;
        } else if(str_eq_ci(p, "ENTER") || str_eq_ci(p, "RET")) {
            key = HID_KEYBOARD_RETURN;
        } else if(str_eq_ci(p, "ESC")) {
            key = HID_KEYBOARD_ESCAPE;
        } else if(str_eq_ci(p, "SPACE")) {
            key = HID_KEYBOARD_SPACEBAR;
        } else if(str_eq_ci(p, "DEL") || str_eq_ci(p, "BKSP")) {
            key = HID_KEYBOARD_DELETE;
        } else if(str_eq_ci(p, "UP")) {
            key = HID_KEYBOARD_UP_ARROW;
            *repeatable = true;
        } else if(str_eq_ci(p, "DOWN")) {
            key = HID_KEYBOARD_DOWN_ARROW;
            *repeatable = true;
        } else if(str_eq_ci(p, "LEFT")) {
            key = HID_KEYBOARD_LEFT_ARROW;
            *repeatable = true;
        } else if(str_eq_ci(p, "RIGHT")) {
            key = HID_KEYBOARD_RIGHT_ARROW;
            *repeatable = true;
        }

        if(!plus) break;
        p = plus + 1;
    }

    if(key == HID_KEYBOARD_NONE) return false;
    *kind = ActKeyboard;
    *code = (uint16_t)(mods | key);
    return true;
}

static void init_builtin_profiles(AppState* state) {
    // 0: Media
    MacroProfile* p0 = &state->profiles[0];
    snprintf(p0->name, sizeof(p0->name), "1:Media");
    p0->slots[SlotUp] = (MacroAction){"Vol+", ActConsumer, HID_CONSUMER_VOLUME_INCREMENT, true};
    p0->slots[SlotDown] = (MacroAction){"Vol-", ActConsumer, HID_CONSUMER_VOLUME_DECREMENT, true};
    p0->slots[SlotLeft] = (MacroAction){"Prev", ActConsumer, HID_CONSUMER_SCAN_PREVIOUS_TRACK, false};
    p0->slots[SlotRight] = (MacroAction){"Next", ActConsumer, HID_CONSUMER_SCAN_NEXT_TRACK, false};
    p0->slots[SlotOk] = (MacroAction){"Play", ActConsumer, HID_CONSUMER_PLAY_PAUSE, false};
    p0->slots[SlotHold] = (MacroAction){"Mute", ActConsumer, HID_CONSUMER_MUTE, false};

    // 1: Call (Meet & Teams)
    MacroProfile* p1 = &state->profiles[1];
    snprintf(p1->name, sizeof(p1->name), "2:Call");
    p1->slots[SlotUp] = (MacroAction){"MeetM", ActKeyboard, KEY_MOD_LEFT_CTRL | HID_KEYBOARD_D, false};
    p1->slots[SlotDown] = (MacroAction){
        "TeamM", ActKeyboard, KEY_MOD_LEFT_CTRL | KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_M, false};
    p1->slots[SlotLeft] = (MacroAction){"MeetC", ActKeyboard, KEY_MOD_LEFT_CTRL | HID_KEYBOARD_E, false};
    p1->slots[SlotRight] = (MacroAction){
        "TeamC", ActKeyboard, KEY_MOD_LEFT_CTRL | KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_O, false};
    p1->slots[SlotOk] = (MacroAction){"Mute", ActConsumer, HID_CONSUMER_MUTE, false};
    p1->slots[SlotHold] = (MacroAction){"Lock", ActKeyboard, KEY_MOD_LEFT_GUI | HID_KEYBOARD_L, false};

    // 2: PC / Dev
    MacroProfile* p2 = &state->profiles[2];
    snprintf(p2->name, sizeof(p2->name), "3:PC/Dev");
    p2->slots[SlotUp] = (MacroAction){
        "TaskM", ActKeyboard, KEY_MOD_LEFT_CTRL | KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_ESCAPE, false};
    p2->slots[SlotDown] = (MacroAction){"Desk", ActKeyboard, KEY_MOD_LEFT_GUI | HID_KEYBOARD_D, false};
    p2->slots[SlotLeft] = (MacroAction){"Undo", ActKeyboard, KEY_MOD_LEFT_CTRL | HID_KEYBOARD_Z, false};
    p2->slots[SlotRight] = (MacroAction){"Redo", ActKeyboard, KEY_MOD_LEFT_CTRL | HID_KEYBOARD_Y, false};
    p2->slots[SlotOk] = (MacroAction){
        "Snip", ActKeyboard, KEY_MOD_LEFT_GUI | KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_S, false};
    p2->slots[SlotHold] = (MacroAction){"Lock", ActKeyboard, KEY_MOD_LEFT_GUI | HID_KEYBOARD_L, false};

    // 3: Custom SD (fallback di default se SD non presente)
    MacroProfile* p3 = &state->profiles[3];
    snprintf(p3->name, sizeof(p3->name), "4:Custom");
    p3->slots[SlotUp] = (MacroAction){"NewTab", ActKeyboard, KEY_MOD_LEFT_CTRL | HID_KEYBOARD_T, false};
    p3->slots[SlotDown] = (MacroAction){"ClsTab", ActKeyboard, KEY_MOD_LEFT_CTRL | HID_KEYBOARD_W, false};
    p3->slots[SlotLeft] = (MacroAction){
        "TabPrv", ActKeyboard, KEY_MOD_LEFT_CTRL | KEY_MOD_LEFT_SHIFT | HID_KEYBOARD_TAB, false};
    p3->slots[SlotRight] = (MacroAction){"TabNxt", ActKeyboard, KEY_MOD_LEFT_CTRL | HID_KEYBOARD_TAB, false};
    p3->slots[SlotOk] = (MacroAction){"Find", ActKeyboard, KEY_MOD_LEFT_CTRL | HID_KEYBOARD_F, false};
    p3->slots[SlotHold] = (MacroAction){"Lock", ActKeyboard, KEY_MOD_LEFT_GUI | HID_KEYBOARD_L, false};
}

static void load_or_create_sd_macros(AppState* state) {
    Storage* storage = furi_record_open(RECORD_STORAGE);
    storage_simply_mkdir(storage, "/ext/apps_data");
    storage_simply_mkdir(storage, MACRO_DIR);

    File* file = storage_file_alloc(storage);
    if(!storage_file_exists(storage, MACRO_FILE)) {
        if(storage_file_open(file, MACRO_FILE, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
            storage_file_write(file, kDefaultMacroFile, strlen(kDefaultMacroFile));
            storage_file_close(file);
        }
    }

    if(storage_file_open(file, MACRO_FILE, FSAM_READ, FSOM_OPEN_EXISTING)) {
        char* buf = malloc(1025);
        if(buf) {
            size_t n = storage_file_read(file, buf, 1024);
            buf[n] = '\0';
            MacroProfile* custom = &state->profiles[3];

            char* line = buf;
            while(line && *line) {
                char* next = strchr(line, '\n');
                if(next) *next = '\0';
                trim_spaces(line);

                if(line[0] != '\0' && line[0] != '#') {
                    char* eq = strchr(line, '=');
                    char* bar = eq ? strchr(eq + 1, '|') : NULL;
                    if(eq && bar) {
                        *eq = '\0';
                        *bar = '\0';
                        char* slot_s = line;
                        char* lbl_s = eq + 1;
                        char* cmb_s = bar + 1;
                        trim_spaces(slot_s);
                        trim_spaces(lbl_s);
                        trim_spaces(cmb_s);

                        int slot = -1;
                        if(str_eq_ci(slot_s, "UP")) slot = SlotUp;
                        else if(str_eq_ci(slot_s, "DOWN")) slot = SlotDown;
                        else if(str_eq_ci(slot_s, "LEFT")) slot = SlotLeft;
                        else if(str_eq_ci(slot_s, "RIGHT")) slot = SlotRight;
                        else if(str_eq_ci(slot_s, "OK")) slot = SlotOk;
                        else if(str_eq_ci(slot_s, "HOLD")) slot = SlotHold;

                        ActionKind kind = ActNone;
                        uint16_t code = 0;
                        bool rep = false;
                        if(slot >= 0 && parse_combo(cmb_s, &kind, &code, &rep)) {
                            snprintf(custom->slots[slot].label, sizeof(custom->slots[slot].label), "%.8s", lbl_s);
                            custom->slots[slot].kind = kind;
                            custom->slots[slot].code = code;
                            custom->slots[slot].repeatable = rep;
                            state->sd_loaded = true;
                        }
                    }
                }
                line = next ? (next + 1) : NULL;
            }
            free(buf);
        }
        storage_file_close(file);
    }

    storage_file_free(file);
    furi_record_close(RECORD_STORAGE);
}

static void run_action(AppState* state, MacroSlot slot, NotificationApp* notifications) {
    MacroAction act;
    furi_mutex_acquire(state->mutex, FuriWaitForever);
    act = state->profiles[state->profile_idx].slots[slot];
    furi_mutex_release(state->mutex);

    if(!furi_hal_hid_is_connected()) {
        furi_mutex_acquire(state->mutex, FuriWaitForever);
        snprintf(state->last_action, sizeof(state->last_action), "Collega USB al PC!");
        furi_mutex_release(state->mutex);
        notification_message(notifications, &sequence_blink_red_100);
        return;
    }

    if(act.kind == ActConsumer) {
        furi_hal_hid_consumer_key_press(act.code);
        furi_delay_ms(18);
        furi_hal_hid_consumer_key_release(act.code);
    } else if(act.kind == ActKeyboard) {
        furi_hal_hid_kb_press(act.code);
        furi_delay_ms(28);
        furi_hal_hid_kb_release_all();
    }

    furi_mutex_acquire(state->mutex, FuriWaitForever);
    snprintf(state->last_action, sizeof(state->last_action), "Inviato: %s", act.label);
    furi_mutex_release(state->mutex);

    notification_message(notifications, &sequence_display_backlight_on);
    notification_message(notifications, &sequence_blink_cyan_10);
}

static void draw_callback(Canvas* canvas, void* ctx) {
    AppState* state = ctx;
    furi_mutex_acquire(state->mutex, FuriWaitForever);

    bool connected = furi_hal_hid_is_connected();
    const MacroProfile* prof = &state->profiles[state->profile_idx];

    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 10, prof->name);

    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(
        canvas, 126, 10, AlignRight, AlignBottom, connected ? "USB OK" : "No USB");
    canvas_draw_line(canvas, 0, 12, 127, 12);

    // Mappa D-Pad dinamica del profilo corrente
    char up_s[16], dn_s[16], lf_s[16], rt_s[16];
    snprintf(up_s, sizeof(up_s), "^ %s", prof->slots[SlotUp].label);
    snprintf(dn_s, sizeof(dn_s), "v %s", prof->slots[SlotDown].label);
    snprintf(lf_s, sizeof(lf_s), "<%s", prof->slots[SlotLeft].label);
    snprintf(rt_s, sizeof(rt_s), "%s>", prof->slots[SlotRight].label);

    canvas_draw_str_aligned(canvas, 64, 21, AlignCenter, AlignCenter, up_s);
    canvas_draw_str_aligned(canvas, 2, 34, AlignLeft, AlignCenter, lf_s);
    canvas_draw_rframe(canvas, 42, 26, 44, 16, 3);
    canvas_draw_str_aligned(canvas, 64, 34, AlignCenter, AlignCenter, prof->slots[SlotOk].label);
    canvas_draw_str_aligned(canvas, 126, 34, AlignRight, AlignCenter, rt_s);
    canvas_draw_str_aligned(canvas, 64, 47, AlignCenter, AlignCenter, dn_s);

    canvas_draw_line(canvas, 0, 53, 127, 53);
    canvas_draw_str_aligned(canvas, 64, 63, AlignCenter, AlignBottom, state->last_action);

    furi_mutex_release(state->mutex);
}

static void input_callback(InputEvent* input_event, void* ctx) {
    FuriMessageQueue* queue = ctx;
    furi_message_queue_put(queue, input_event, FuriWaitForever);
}

int32_t desk_macro_app(void* p) {
    UNUSED(p);

    AppState* state = malloc(sizeof(AppState));
    memset(state, 0, sizeof(AppState));
    state->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    init_builtin_profiles(state);
    load_or_create_sd_macros(state);
    snprintf(state->last_action, sizeof(state->last_action), "B:Profilo | Hold B:Esci");

    FuriMessageQueue* queue = furi_message_queue_alloc(12, sizeof(InputEvent));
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

            if(event.key == InputKeyBack && event.type == InputTypeShort) {
                furi_mutex_acquire(state->mutex, FuriWaitForever);
                state->profile_idx = (state->profile_idx + 1) % 4;
                snprintf(
                    state->last_action,
                    sizeof(state->last_action),
                    "HoldOK:%s | HoldB:Esci",
                    state->profiles[state->profile_idx].slots[SlotHold].label);
                furi_mutex_release(state->mutex);
            } else if(event.key == InputKeyOk && event.type == InputTypeShort) {
                run_action(state, SlotOk, notifications);
            } else if(event.key == InputKeyOk && event.type == InputTypeLong) {
                run_action(state, SlotHold, notifications);
            } else if(
                event.key == InputKeyUp || event.key == InputKeyDown ||
                event.key == InputKeyLeft || event.key == InputKeyRight) {
                MacroSlot slot = SlotUp;
                if(event.key == InputKeyDown) slot = SlotDown;
                else if(event.key == InputKeyLeft) slot = SlotLeft;
                else if(event.key == InputKeyRight) slot = SlotRight;

                bool rep = state->profiles[state->profile_idx].slots[slot].repeatable;
                if(event.type == InputTypePress || (rep && event.type == InputTypeRepeat)) {
                    run_action(state, slot, notifications);
                }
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
    free(state);

    return 0;
}
