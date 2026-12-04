/* SPDX-FileCopyrightText: 2026 BFU Electronics LTD
 * SPDX-License-Identifier: Apache-2.0 */
#include <string.h>
#include "app.h"
#include "utf8.h"

#define BIT(pos)    (1ull << (pos))

/* Perceptual brightness level -> PWM duty (gamma 2.2, strictly increasing, 63 -> 255) */
static const uint8_t BL_DUTY[BL_LEVELS] = {
      0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,  15,
     16,  17,  18,  19,  20,  23,  25,  28,  31,  33,  36,  40,  43,  46,  50,  54,
     57,  61,  66,  70,  74,  79,  84,  89,  94,  99, 105, 110, 116, 122, 128, 134,
    140, 147, 153, 160, 167, 174, 182, 189, 197, 205, 213, 221, 229, 238, 246, 255,
};

/* ------------------------------------------------------------------ helpers */

static uint8_t state_byte(const app_t *a)
{
    return (uint8_t)((a->lang_ua ? UAKB_STATE_LANG_UA : 0u) | (a->caps ? UAKB_STATE_CAPS : 0u));
}

static uint8_t mods_from(const app_t *a)
{
    uint8_t m = 0;
    if (a->stable & BIT(POS_SHIFT)) m |= UAKB_MOD_SHIFT;
    if (a->stable & BIT(POS_CTRL))  m |= UAKB_MOD_CTRL;
    if (a->stable & BIT(POS_ALT))   m |= UAKB_MOD_ALT;
    if (a->stable & BIT(POS_FN))    m |= UAKB_MOD_FN;
    return m;
}

__attribute__((weak)) void app_event_hook(const uint8_t ev[UAKB_EVENT_SIZE])
{
    (void)ev;
}

static void emit(app_t *a, const uint8_t ev[UAKB_EVENT_SIZE])
{
    app_lock();
    const bool ok = fifo_push(&a->fifo, ev);
    if (!ok) {
        a->overflow = 1;
    }
    app_unlock();
    if (ok) {
        app_event_hook(ev);
    }
}

static void emit_special(app_t *a, uint8_t pos, uint8_t mods, uint8_t code)
{
    uint8_t ev[UAKB_EVENT_SIZE] = { UAKB_EV_PRESS, pos, mods, state_byte(a), 0, code, 0, 0 };
    emit(a, ev);
}

/* level that gives the duty closest to v (used when the host writes BACKLIGHT) */
static uint8_t level_of(uint8_t v)
{
    uint8_t best = 1;
    for (uint8_t l = 1; l < BL_LEVELS; l++) {
        const int d = (int)BL_DUTY[l] - (int)v, db = (int)BL_DUTY[best] - (int)v;
        if ((d < 0 ? -d : d) < (db < 0 ? -db : db)) {
            best = l;
        }
    }
    return best;
}

static void bl_apply_level(app_t *a, uint8_t level)
{
    a->bl_level = level;
    a->backlight = BL_DUTY[level];
}

static uint32_t ms(uint8_t ten_ms)
{
    return (uint32_t)(ten_ms ? ten_ms : 1u) * 10u;
}

/* ------------------------------------------------------------------ keys */

static void on_press(app_t *a, uint8_t pos, uint32_t now)
{
    const uint8_t mods = mods_from(a);
    const kact_t act = keymap_resolve(pos, a->lang_ua, (mods & UAKB_MOD_SHIFT) != 0,
                                      (mods & UAKB_MOD_FN) != 0, a->caps,
                                      (a->config & UAKB_CFG_APOS_ASCII) != 0);
    if (act == KA_NONE || KA_IS_MOD(act)) {
        return;
    }
    if (!(KA_IS_SPECIAL(act) && (act & 0xFFu) == UAKB_SP_CAPS)) {
        a->caps_arm = 0;
    }
    if (KA_IS_SPECIAL(act)) {
        const uint8_t code = (uint8_t)(act & 0xFFu);
        if (code == UAKB_SP_LANG) {
            a->lang_ua = !a->lang_ua;
            emit_special(a, pos, mods, code);
            return;
        }
        if (code == UAKB_SP_CAPS) {
            /* toggled on Shift release, only if no other key was pressed meanwhile */
            a->caps_arm = 1;
            return;
        }
        if (code == UAKB_SP_LIGHT) {
            /* decided on release (tap) or after BL_HOLD_MS (hold), see bl_tick / on_release */
            a->bl_hold_pos = (int16_t)pos;
            a->bl_hold_t0 = now;
            a->bl_ramping = 0;
            a->bl_mods = mods;
            return;
        }
    }

    uint8_t *p = a->payload[pos];
    memset(p, 0, UAKB_EVENT_SIZE);
    p[0] = UAKB_EV_PRESS;
    p[1] = pos;
    p[2] = mods;
    p[3] = state_byte(a);
    if (KA_IS_TEXT(act)) {
        uint8_t u[4];
        (void)utf8_encode(act, u);
        memcpy(&p[4], u, 4);
    } else {
        p[5] = (uint8_t)(act & 0xFFu);
    }
    emit(a, p);
    a->reported |= BIT(pos);

    if (a->config & UAKB_CFG_REPEAT) {
        a->repeat_pos = (int16_t)pos;
        a->repeat_due = now + ms(a->repeat_delay);
    }
}

static void on_release(app_t *a, uint8_t pos)
{
    if (a->bl_hold_pos == (int16_t)pos) {
        a->bl_hold_pos = -1;
        if (a->bl_ramping) {
            a->bl_ramping = 0;
            a->bl_dir = (int8_t)-a->bl_dir;             /* next hold goes the other way */
        } else if (a->backlight) {
            a->backlight = 0;                           /* tap: off, level is remembered */
        } else {
            bl_apply_level(a, a->bl_level);             /* tap: on at the remembered level */
        }
        emit_special(a, pos, a->bl_mods, UAKB_SP_LIGHT);
    }
    if (pos == POS_SHIFT && a->caps_arm) {
        a->caps_arm = 0;
        a->caps = !a->caps;
        emit_special(a, pos, mods_from(a), UAKB_SP_CAPS);
    }
    if (a->repeat_pos == (int16_t)pos) {
        a->repeat_pos = -1;
    }
    if (a->reported & BIT(pos)) {
        a->reported &= ~BIT(pos);
        if (a->config & UAKB_CFG_RELEASES) {
            uint8_t ev[UAKB_EVENT_SIZE];
            memcpy(ev, a->payload[pos], UAKB_EVENT_SIZE);
            ev[0] = UAKB_EV_RELEASE;
            ev[2] = mods_from(a);
            emit(a, ev);
        }
    }
}

static void km_load_edit(app_t *a)
{
    for (unsigned i = 0; i < KM_ENTRIES; i++) {
        a->km.act[i] = keymap_entry((uint8_t)(i / KEY_COUNT), (uint8_t)(i % KEY_COUNT));
    }
}

static void km_status_custom(app_t *a)
{
    a->km_status = (uint8_t)((a->km_status & ~UAKB_KM_CUSTOM) | (keymap_is_custom() ? UAKB_KM_CUSTOM : 0u));
}

void app_keymap_attach(app_t *a, const keymap_image_t *img)
{
    keymap_use(img != NULL && keymap_image_valid(img) ? img->act : NULL);
    km_status_custom(a);
    km_load_edit(a);
}

void app_service(app_t *a)
{
    const km_request_t req = a->km_request;
    if (req == KM_REQ_NONE) {
        return;
    }
    if (req == KM_REQ_EDIT) {
        km_load_edit(a);
        a->km_layer = a->km_pos = a->km_byte = 0;
        a->km_status &= (uint8_t)~UAKB_KM_BUSY;
        a->km_request = KM_REQ_NONE;
        return;
    }
    bool ok = false;
    if (req == KM_REQ_SAVE) {
        a->km.magic = KM_MAGIC;
        a->km.version = KM_IMAGE_VERSION;
        a->km.entries = KM_ENTRIES;
        a->km.reserved = 0;
        a->km.crc = keymap_crc32(a->km.act, sizeof(a->km.act));
        if (keymap_image_valid(&a->km)) {
            keymap_use(NULL);                   /* the old user keymap lives in the page being erased */
            const keymap_image_t *st = app_keymap_write(&a->km);
            ok = st != NULL && memcmp(st, &a->km, sizeof(a->km)) == 0 && keymap_image_valid(st);
            if (ok) {
                keymap_use(st->act);
            }
        }
        /* refused before writing: the active keymap is unchanged */
    } else {
        keymap_use(NULL);
        ok = app_keymap_erase();
    }
    km_status_custom(a);
    km_load_edit(a);
    a->km_layer = a->km_pos = a->km_byte = 0;
    a->km_status = (uint8_t)((a->km_status & ~(UAKB_KM_BUSY | UAKB_KM_ERROR)) | (ok ? 0u : UAKB_KM_ERROR));
    a->km_request = KM_REQ_NONE;
}

void app_init(app_t *a)
{
    memset(a, 0, sizeof(*a));
    fifo_init(&a->fifo);
    a->repeat_pos = -1;
    a->lang_ua = 1;
    a->config = UAKB_CFG_DEFAULT;
    a->repeat_delay = UAKB_REPEAT_DELAY_DEFAULT;
    a->repeat_rate = UAKB_REPEAT_RATE_DEFAULT;
    a->led_mode = UAKB_LED_AUTO;
    a->expect_ptr = true;
    a->bl_level = BL_LEVEL_DEFAULT;
    a->bl_dir = -1;                     /* first hold while on dims; a hold from off always brightens */
    a->bl_hold_pos = -1;
    km_status_custom(a);
    km_load_edit(a);
}

/* Hold of the backlight key: after BL_HOLD_MS the brightness moves one level every BL_STEP_MS
 * and stops at the ends (level 1 .. BL_LEVELS-1). Starting from off it ramps up from level 1. */
static void bl_tick(app_t *a, uint32_t now)
{
    if (a->bl_hold_pos < 0) {
        return;
    }
    if (!a->bl_ramping) {
        if ((int32_t)(now - a->bl_hold_t0) < (int32_t)BL_HOLD_MS) {
            return;
        }
        a->bl_ramping = 1;
        if (a->backlight == 0) {
            a->bl_dir = 1;
            bl_apply_level(a, 1);
        }
        a->bl_next_step = now + BL_STEP_MS;
        a->last_activity_ms = now;
        return;
    }
    if ((int32_t)(now - a->bl_next_step) < 0) {
        return;
    }
    a->bl_next_step = now + BL_STEP_MS;
    a->last_activity_ms = now;
    const int next = (int)a->bl_level + a->bl_dir;
    if (next >= 1 && next < (int)BL_LEVELS) {
        bl_apply_level(a, (uint8_t)next);
    }
}

static void debounce_key(app_t *a, uint8_t pos, uint64_t raw, uint32_t now)
{
    const bool down = (raw & BIT(pos)) != 0;
    const bool was = (a->stable & BIT(pos)) != 0;
    if (down == was) {
        a->integ[pos] = 0;
        return;
    }
    const uint8_t need = (!down && pos == POS_SPACE) ? SPACE_RELEASE_MS : DEBOUNCE_MS;
    if (++a->integ[pos] < need) {
        return;
    }
    a->integ[pos] = 0;
    a->last_activity_ms = now;
    if (down) {
        a->stable |= BIT(pos);
        on_press(a, pos, now);
    } else {
        a->stable &= ~BIT(pos);
        on_release(a, pos);
    }
}

/* Modifiers settle first (Fn before the others, so Fn+Shift gives Caps), then the
 * remaining keys see the modifier state of the same millisecond. */
static const uint8_t MOD_ORDER[] = { POS_FN, POS_SHIFT, POS_CTRL, POS_ALT };

static bool is_mod_pos(uint8_t pos)
{
    for (unsigned i = 0; i < sizeof(MOD_ORDER); i++) {
        if (MOD_ORDER[i] == pos) {
            return true;
        }
    }
    return false;
}

void app_tick(app_t *a, uint64_t raw, uint32_t now)
{
    for (unsigned i = 0; i < sizeof(MOD_ORDER); i++) {
        debounce_key(a, MOD_ORDER[i], raw, now);
    }
    for (uint8_t pos = 0; pos < KEY_COUNT; pos++) {
        if (keymap_present(pos) && !is_mod_pos(pos)) {
            debounce_key(a, pos, raw, now);
        }
    }

    bl_tick(a, now);

    if (a->repeat_pos >= 0) {
        if (!(a->config & UAKB_CFG_REPEAT)) {
            a->repeat_pos = -1;
        } else if (!(raw & BIT(a->repeat_pos))) {
            /* the key is open right now (its release is being debounced, or the Space cap rocks):
             * no repeat until it is closed again, so no repeat ever follows the finger lifting */
        } else if ((int32_t)(now - a->repeat_due) >= 0) {
            uint8_t ev[UAKB_EVENT_SIZE];
            memcpy(ev, a->payload[a->repeat_pos], UAKB_EVENT_SIZE);
            ev[0] = UAKB_EV_REPEAT;
            emit(a, ev);
            a->repeat_due = now + ms(a->repeat_rate);
            a->last_activity_ms = now;
        }
    }
}

bool app_busy(const app_t *a)
{
    if (a->stable != 0 || a->repeat_pos >= 0) {
        return true;
    }
    for (uint8_t i = 0; i < KEY_COUNT; i++) {
        if (a->integ[i]) {
            return true;
        }
    }
    return false;
}

bool app_int_asserted(const app_t *a)
{
    return (a->config & UAKB_CFG_INT_EN) && fifo_count(&a->fifo) > 0;
}

/* ------------------------------------------------------------------ registers */

static uint8_t reg_read(app_t *a, uint8_t addr)
{
    switch (addr) {
    case UAKB_REG_ID:           return UAKB_ID;
    case UAKB_REG_VER_MAJOR:    return UAKB_VERSION_MAJOR;
    case UAKB_REG_VER_MINOR:    return UAKB_VERSION_MINOR;
    case UAKB_REG_STATUS: {
        uint8_t s = state_byte(a);              /* bit0 UA, bit1 Caps, same as event[3] */
        if (a->overflow) {
            s |= UAKB_STATUS_OVERFLOW;          /* cleared in app_i2c_end once the byte was sent */
        }
        return s;
    }
    case UAKB_REG_COUNT:        return fifo_count(&a->fifo);
    case UAKB_REG_CONFIG:       return a->config;
    case UAKB_REG_REPEAT_DELAY: return a->repeat_delay;
    case UAKB_REG_REPEAT_RATE:  return a->repeat_rate;
    case UAKB_REG_LANG:         return a->lang_ua ? 1u : 0u;
    case UAKB_REG_LED:          return a->led_mode;
    case UAKB_REG_BACKLIGHT:    return a->backlight;
    case UAKB_REG_KEYMAP:       return a->km_status;
    case UAKB_REG_KM_LAYER:     return a->km_layer;
    case UAKB_REG_KM_POS:       return a->km_pos;
    default:                    return 0;
    }
}

static void reg_write(app_t *a, uint8_t addr, uint8_t v)
{
    switch (addr) {
    case UAKB_REG_CONFIG:       a->config = (uint8_t)(v & 0x1Fu); break;
    case UAKB_REG_REPEAT_DELAY: a->repeat_delay = v ? v : 1u; break;
    case UAKB_REG_REPEAT_RATE:  a->repeat_rate = v ? v : 1u; break;
    case UAKB_REG_LANG:         a->lang_ua = v ? 1u : 0u; break;
    case UAKB_REG_LED:          if (v <= UAKB_LED_ON) a->led_mode = v; break;
    case UAKB_REG_BACKLIGHT:
        a->backlight = v;
        if (v) {
            a->bl_level = level_of(v);      /* the key continues from what the host set */
        }
        break;
    case UAKB_REG_KM_LAYER:     a->km_layer = v; a->km_byte = 0; break;
    case UAKB_REG_KM_POS:       a->km_pos = v; a->km_byte = 0; break;
    default:                    break;          /* read-only or unused */
    }
}

/* KM_DATA cursor: 4 bytes per action, then the next key, then the next layer.
 * Returns the entry index, or -1 once past the last layer or with a bad cursor. */
static int km_index(const app_t *a)
{
    if (a->km_layer >= KM_LAYERS || a->km_pos >= KEY_COUNT) {
        return -1;
    }
    return a->km_layer * (int)KEY_COUNT + a->km_pos;
}

static void km_retreat(app_t *a)
{
    if (a->km_byte > 0u) {
        a->km_byte--;
        return;
    }
    a->km_byte = 3;
    if (a->km_pos > 0u) {
        a->km_pos--;
    } else {
        a->km_pos = KEY_COUNT - 1u;
        a->km_layer--;
    }
}

static void km_advance(app_t *a)
{
    if (++a->km_byte < 4u) {
        return;
    }
    a->km_byte = 0;
    if (++a->km_pos >= KEY_COUNT) {
        a->km_pos = 0;
        a->km_layer++;
    }
}

static void km_data_write(app_t *a, uint8_t b)
{
    const int i = km_index(a);
    if (i < 0 || (a->km_status & UAKB_KM_BUSY)) {
        return;
    }
    const unsigned sh = 8u * a->km_byte;
    a->km.act[i] = (a->km.act[i] & ~(0xFFu << sh)) | ((kact_t)b << sh);
    km_advance(a);
}

static uint8_t km_data_read(app_t *a)
{
    const int i = km_index(a);
    if (i < 0) {
        return 0;
    }
    const uint8_t v = (uint8_t)(keymap_entry(a->km_layer, a->km_pos) >> (8u * a->km_byte));
    km_advance(a);
    a->rd_last_moved_km = true;
    return v;
}

void app_i2c_write_begin(app_t *a)
{
    a->expect_ptr = true;
    a->cmd_len = 0;
}

void app_i2c_write_byte(app_t *a, uint8_t b)
{
    if (a->expect_ptr) {
        a->ptr = b;
        a->expect_ptr = false;
        return;
    }
    if (a->ptr == UAKB_REG_COMMAND) {
        if (a->cmd_len < sizeof(a->cmd)) {
            a->cmd[a->cmd_len++] = b;
        }
        return;
    }
    if (a->ptr == UAKB_REG_KM_DATA) {
        km_data_write(a, b);
        return;
    }
    reg_write(a, a->ptr, b);
    if (a->ptr != UAKB_REG_FIFO) {
        a->ptr++;
    }
}

void app_i2c_read_begin(app_t *a)
{
    a->rd_ptr = a->ptr;
    a->rd_ev = 0;
    a->rd_byte = 0;
    a->rd_fifo_loaded = 0;
    a->rd_last_was_fifo = false;
    a->rd_snapshot = fifo_count(&a->fifo);
    a->rd_regs_loaded = 0;
    a->rd_status_at = 0;
    a->rd_last_moved_km = false;
}

uint8_t app_i2c_read_byte(app_t *a)
{
    if (a->rd_ptr == UAKB_REG_FIFO) {
        uint8_t v = (a->rd_ev < a->rd_snapshot) ? fifo_peek(&a->fifo, a->rd_ev, a->rd_byte) : 0u;
        if (++a->rd_byte >= UAKB_EVENT_SIZE) {
            a->rd_byte = 0;
            a->rd_ev++;
        }
        a->rd_fifo_loaded++;
        a->rd_last_was_fifo = true;
        return v;
    }
    a->rd_last_was_fifo = false;
    a->rd_last_moved_km = false;
    if (a->rd_ptr == UAKB_REG_KM_DATA) {
        return km_data_read(a);
    }
    if (a->rd_regs_loaded < 255u) {
        a->rd_regs_loaded++;
    }
    if (a->rd_ptr == UAKB_REG_STATUS && a->rd_status_at == 0u) {
        a->rd_status_at = a->rd_regs_loaded;
    }
    return reg_read(a, a->rd_ptr++);
}

void app_i2c_end(app_t *a, bool was_read, uint8_t unsent)
{
    if (was_read) {
        /* STATUS clears the overflow flag only if its byte really left the wire: the byte
         * preloaded for a NACKed transfer is never sent. */
        if (a->rd_status_at != 0u &&
            !(unsent && !a->rd_last_was_fifo && a->rd_status_at == a->rd_regs_loaded)) {
            a->overflow = 0;
        }
        uint16_t sent = a->rd_fifo_loaded;
        if (a->rd_last_was_fifo && unsent && sent) {
            sent--;
        }
        uint8_t pops = (uint8_t)(sent / UAKB_EVENT_SIZE);
        if (pops > a->rd_snapshot) {
            pops = a->rd_snapshot;
        }
        if (pops) {
            fifo_pop(&a->fifo, pops);
        }
        if (unsent && a->rd_last_moved_km) {
            km_retreat(a);                      /* the preloaded keymap byte was never sent */
        }
        return;
    }
    if (a->ptr == UAKB_REG_COMMAND && a->cmd_len) {
        const bool confirmed = a->cmd_len >= 2 && a->cmd[1] == UAKB_CMD_CONFIRM;
        switch (a->cmd[0]) {
        case UAKB_CMD_CLEAR_FIFO: fifo_clear(&a->fifo); break;
        case UAKB_CMD_RESET:      if (confirmed) a->pending = PENDING_RESET; break;
        case UAKB_CMD_BOOTLOADER: if (confirmed) a->pending = PENDING_BOOTLOADER; break;
        case UAKB_CMD_KM_EDIT:                  /* the copy runs in app_service: too long for the interrupt */
            if (!(a->km_status & UAKB_KM_BUSY)) {
                a->km_status |= UAKB_KM_BUSY;
                a->km_request = KM_REQ_EDIT;
            }
            break;
        case UAKB_CMD_KM_SAVE:
        case UAKB_CMD_KM_DEFAULT:
            if (confirmed && !(a->km_status & UAKB_KM_BUSY)) {
                a->km_status |= UAKB_KM_BUSY;
                a->km_request = a->cmd[0] == UAKB_CMD_KM_SAVE ? KM_REQ_SAVE : KM_REQ_DEFAULT;
            }
            break;
        default: break;
        }
        a->cmd_len = 0;
    }
}
