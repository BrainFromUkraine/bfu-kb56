/* SPDX-FileCopyrightText: 2026 BFU Electronics LTD
 * SPDX-License-Identifier: Apache-2.0 */
#ifndef UAKB_KEYMAP_H
#define UAKB_KEYMAP_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "protocol.h"

/* A key action:
 *   0                    no key at this matrix position
 *   1 .. 0x10FFFF        Unicode text (control characters included)
 *   KA_SPECIAL(code)     non-text key, code = UAKB_SP_*
 *   KA_MOD(bit)          modifier key, bit = UAKB_MOD_*
 *   KA_APOS              the UA apostrophe (U+02BC or ASCII, depends on CONFIG)
 * In a base layer (UA, EN, Fn) an action may also carry KA_CAPS_FLAG: the key is a letter,
 * so Caps Lock swaps it with the same key of the shifted layer. */
typedef uint32_t kact_t;

#define KA_NONE             0u
#define KA_SPECIAL_FLAG     0x80000000u
#define KA_MOD_FLAG         0x40000000u
#define KA_APOS             0x20000000u
#define KA_CAPS_FLAG        0x10000000u
#define KA_SPECIAL(code)    (KA_SPECIAL_FLAG | (uint32_t)(code))
#define KA_MOD(bit)         (KA_MOD_FLAG | (uint32_t)(bit))

#define KA_IS_TEXT(a)       ((a) != 0u && (a) <= 0x10FFFFu)
#define KA_IS_SPECIAL(a)    (((a) & KA_SPECIAL_FLAG) != 0u)
#define KA_IS_MOD(a)        (((a) & KA_MOD_FLAG) != 0u)

#define KEY_COUNT           (UAKB_ROWS * UAKB_COLS)

/* Physical positions used by the keyboard core */
#define POS_SHIFT           UAKB_KEYCODE(3, 0)
#define POS_FN              UAKB_KEYCODE(4, 0)
#define POS_CTRL            UAKB_KEYCODE(4, 1)
#define POS_ALT             UAKB_KEYCODE(4, 2)
#define POS_LANG            UAKB_KEYCODE(4, 3)  /* language key; with Fn: backlight */
#define POS_SPACE           UAKB_KEYCODE(4, 5)  /* two switches in parallel under one long cap */

/* Layers of a keymap, in the order they are stored and sent over I2C */
#define KM_LAYER_UA         0u
#define KM_LAYER_UA_SHIFT   1u
#define KM_LAYER_EN         2u
#define KM_LAYER_EN_SHIFT   3u
#define KM_LAYER_FN         4u
#define KM_LAYER_FN_SHIFT   5u
#define KM_LAYERS           6u
#define KM_ENTRIES          (KM_LAYERS * KEY_COUNT)     /* 360 */

/* A user keymap as stored in flash. crc covers act[]. */
#define KM_MAGIC            0x50414D4Bu                 /* "KMAP" */
#define KM_IMAGE_VERSION    1u
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t entries;
    uint32_t crc;
    uint32_t reserved;
    kact_t   act[KM_ENTRIES];
} keymap_image_t;

/* Use a user keymap (entries indexed layer * KEY_COUNT + pos), or NULL for the built-in one.
 * Fixed positions always keep their built-in actions. */
void keymap_use(const kact_t *custom);
bool keymap_is_custom(void);

/* Action stored for a layer and position in the active keymap, KA_CAPS_FLAG included. */
kact_t keymap_entry(uint8_t layer, uint8_t pos);

/* Positions that cannot be changed: Shift, Fn, Ctrl, Alt, the language key and the
 * positions without a switch. */
bool keymap_fixed(uint8_t pos);

/* True if a user keymap may hold this action at a changeable position. */
bool keymap_action_allowed(kact_t a);

/* True if the image has the right header and CRC and only allowed actions. */
bool keymap_image_valid(const keymap_image_t *img);

uint32_t keymap_crc32(const void *data, size_t len);

/* Resolve what a key does for the given state. */
kact_t keymap_resolve(uint8_t pos, bool lang_ua, bool shift, bool fn, bool caps, bool apos_ascii);

/* True if pos is a populated key position. */
bool keymap_present(uint8_t pos);

#endif
