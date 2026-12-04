/* SPDX-FileCopyrightText: 2026 BFU Electronics LTD
 * SPDX-License-Identifier: Apache-2.0 */
/*
 * Host tests for the hardware-independent firmware logic.
 * Build & run:  make -C tests
 * The expected layout below is written independently of src/app/keymap.c on purpose.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../src/app/app.h"
#include "../src/app/utf8.h"

void app_lock(void) {}
void app_unlock(void) {}

/* keymap storage stand-in for the flash page */
static keymap_image_t fake_flash;
static int fake_fail;                         /* 1 = write fails, 2 = write reports success but a bit is wrong */
static int fake_writes;

const keymap_image_t *app_keymap_write(const keymap_image_t *img)
{
    fake_writes++;
    memset(&fake_flash, 0xFF, sizeof(fake_flash));
    if (fake_fail == 1) {
        return NULL;
    }
    memcpy(&fake_flash, img, sizeof(fake_flash));
    if (fake_fail == 2) {
        fake_flash.act[100] ^= 0x10u;
    }
    return &fake_flash;
}

bool app_keymap_erase(void)
{
    memset(&fake_flash, 0xFF, sizeof(fake_flash));
    return true;
}

static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static app_t A;
static uint32_t now;

static void run(uint64_t raw, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        app_tick(&A, raw, now++);
    }
}

#define K(r, c) (1ull << UAKB_KEYCODE(r, c))

/* press keys (bitmask) for 20 ms then release for 20 ms */
static void tap(uint64_t hold)
{
    run(hold, 20);
    run(0, 20);
}

/* Read one whole event through the I2C slave callbacks, like a real master:
 * write pointer, then read 8 bytes; the slave preloads one extra byte that is never sent. */
static int read_event(uint8_t ev[8])
{
    app_i2c_write_begin(&A);
    app_i2c_write_byte(&A, UAKB_REG_FIFO);
    app_i2c_end(&A, false, 0);
    app_i2c_read_begin(&A);
    for (int i = 0; i < 8; i++) ev[i] = app_i2c_read_byte(&A);
    (void)app_i2c_read_byte(&A);              /* preloaded, not transmitted */
    app_i2c_end(&A, true, 1);
    return ev[0] != UAKB_EV_NONE;
}

static uint8_t read_reg(uint8_t reg)
{
    app_i2c_write_begin(&A);
    app_i2c_write_byte(&A, reg);
    app_i2c_end(&A, false, 0);
    app_i2c_read_begin(&A);
    uint8_t v = app_i2c_read_byte(&A);
    (void)app_i2c_read_byte(&A);
    app_i2c_end(&A, true, 1);
    return v;
}

static void write_reg(uint8_t reg, uint8_t v)
{
    app_i2c_write_begin(&A);
    app_i2c_write_byte(&A, reg);
    app_i2c_write_byte(&A, v);
    app_i2c_end(&A, false, 0);
}

static void drain(void)
{
    uint8_t ev[8];
    while (read_event(ev)) {}
}

static void reset_keep_keymap(void)
{
    app_init(&A);
    now = 1000;
}

static void reset(void)
{
    keymap_use(NULL);
    reset_keep_keymap();
}

/* --------------------------------------------------------------- expected layout */
/* "" = no text; then the special code is checked. NULL = position not populated. */
typedef struct { const char *txt; uint8_t sp; } exp_t;
#define T(s)  { s, 0 }
#define S(c)  { "", c }
#define N     { NULL, 0 }
#define MOD   { "MOD", 0 }

static const char *UA_TXT[5][12] = {
    { "ʼ","1","2","3","4","5","6","7","8","9","0","\b" },
    { "й","ц","у","к","е","н","г","ш","щ","з","х","ї" },
    { "ф","і","в","а","п","р","о","л","д","ж","є","\n" },
    { NULL,"я","ч","с","м","и","т","ь","б","ю",NULL,"." },
    { NULL,NULL,NULL,NULL,NULL," ",NULL,NULL,NULL,NULL,NULL,NULL },
};
static const char *UA_S_TXT[5][12] = {
    { "₴","!","\"","№",";","%",":","?","*","(",")","\b" },
    { "Й","Ц","У","К","Е","Н","Г","Ш","Щ","З","Х","Ї" },
    { "Ф","І","В","А","П","Р","О","Л","Д","Ж","Є","\n" },
    { NULL,"Я","Ч","С","М","И","Т","Ь","Б","Ю",NULL,"," },
    { NULL,NULL,NULL,NULL,NULL," ",NULL,NULL,NULL,NULL,NULL,NULL },
};
static const char *EN_TXT[5][12] = {
    { "`","1","2","3","4","5","6","7","8","9","0","\b" },
    { "q","w","e","r","t","y","u","i","o","p","[","]" },
    { "a","s","d","f","g","h","j","k","l",";","'","\n" },
    { NULL,"z","x","c","v","b","n","m",",",".",NULL,"/" },
    { NULL,NULL,NULL,NULL,NULL," ",NULL,NULL,NULL,NULL,NULL,NULL },
};
static const char *EN_S_TXT[5][12] = {
    { "~","!","@","#","$","%","^","&","*","(",")","\b" },
    { "Q","W","E","R","T","Y","U","I","O","P","{","}" },
    { "A","S","D","F","G","H","J","K","L",":","\"","\n" },
    { NULL,"Z","X","C","V","B","N","M","<",">",NULL,"?" },
    { NULL,NULL,NULL,NULL,NULL," ",NULL,NULL,NULL,NULL,NULL,NULL },
};
static const char *FN_TXT[5][12] = {
    { "\x1b",NULL,NULL,NULL,NULL,NULL,NULL,NULL,NULL,NULL,NULL,"\x7f" },
    { "\t","-","_","=","+","~","ґ","[","]","{","}","\\" },
    { "!","@","#","$","%","^","&","*","(",")","\"",NULL },
    { NULL,"`","|","/","?",":",";","'","<",">",NULL,"," },
    { NULL,NULL,NULL,NULL,NULL," ",NULL,NULL,NULL,NULL,NULL,NULL },
};

static void check_text(const char *layer, int r, int c, uint64_t mods_keys, const char *want)
{
    tap(mods_keys | K(r, c));
    uint8_t ev[8];
    int got = read_event(ev);
    CHECK(got, "%s r%d c%d: no event", layer, r, c);
    if (!got) return;
    char txt[5] = {0};
    memcpy(txt, &ev[4], 4);
    CHECK(strcmp(txt, want) == 0, "%s r%d c%d: got '%s' want '%s'", layer, r, c, txt, want);
    CHECK(ev[1] == UAKB_KEYCODE(r, c), "%s r%d c%d: keycode %u", layer, r, c, ev[1]);
    drain();
}

static void check_layers(int keep_keymap)
{
    const char *(*tables[])[12] = { UA_TXT, UA_S_TXT, EN_TXT, EN_S_TXT, FN_TXT };
    const char *names[] = { "UA", "UA+Shift", "EN", "EN+Shift", "Fn" };
    const uint64_t mods[] = { 0, K(3, 0), 0, K(3, 0), K(4, 0) };
    const int ua[] = { 1, 1, 0, 0, 1 };
    for (int L = 0; L < 5; L++) {
        if (keep_keymap) reset_keep_keymap(); else reset();
        A.lang_ua = (uint8_t)ua[L];
        for (int r = 0; r < 5; r++)
            for (int c = 0; c < 12; c++)
                if (tables[L][r][c]) check_text(names[L], r, c, mods[L], tables[L][r][c]);
    }
}

static void test_layers(void)
{
    check_layers(0);
}

/* ------------------------------------------------------------------- keymap */

static void check_special(uint64_t keys, uint8_t code, const char *what);

static void command(uint8_t code, int confirm)
{
    app_i2c_write_begin(&A);
    app_i2c_write_byte(&A, UAKB_REG_COMMAND);
    app_i2c_write_byte(&A, code);
    if (confirm) app_i2c_write_byte(&A, UAKB_CMD_CONFIRM);
    app_i2c_end(&A, false, 0);
}

/* write actions from (layer, pos) on, in one transaction, like the ESP32 web tool */
static void km_write(uint8_t layer, uint8_t pos, const kact_t *acts, unsigned n)
{
    app_i2c_write_begin(&A);
    app_i2c_write_byte(&A, UAKB_REG_KM_LAYER);
    app_i2c_write_byte(&A, layer);
    app_i2c_write_byte(&A, pos);
    for (unsigned i = 0; i < n; i++)
        for (unsigned b = 0; b < 4; b++) app_i2c_write_byte(&A, (uint8_t)(acts[i] >> (8 * b)));
    app_i2c_end(&A, false, 0);
}

static void km_read(uint8_t layer, uint8_t pos, kact_t *acts, unsigned n)
{
    app_i2c_write_begin(&A);
    app_i2c_write_byte(&A, UAKB_REG_KM_LAYER);
    app_i2c_write_byte(&A, layer);
    app_i2c_write_byte(&A, pos);
    app_i2c_end(&A, false, 0);
    app_i2c_read_begin(&A);
    for (unsigned i = 0; i < n; i++) {
        acts[i] = 0;
        for (unsigned b = 0; b < 4; b++) acts[i] |= (kact_t)app_i2c_read_byte(&A) << (8 * b);
    }
    (void)app_i2c_read_byte(&A);              /* preloaded, not transmitted */
    app_i2c_end(&A, true, 1);
}

static void edit(void)
{
    command(UAKB_CMD_KM_EDIT, 0);
    CHECK(A.km_status & UAKB_KM_BUSY, "edit copy waits for the main loop");
    app_service(&A);
}

static void save(void)
{
    command(UAKB_CMD_KM_SAVE, 1);
    app_service(&A);
}

static void test_keymap_read(void)
{
    reset();
    CHECK(read_reg(UAKB_REG_KEYMAP) == 0, "built-in keymap after reset");
    static kact_t all[KM_ENTRIES];
    km_read(0, 0, all, KM_ENTRIES);           /* whole keymap in one read, 1440 bytes */
    int same = 1;
    for (unsigned i = 0; i < KM_ENTRIES; i++)
        if (all[i] != keymap_entry((uint8_t)(i / KEY_COUNT), (uint8_t)(i % KEY_COUNT))) same = 0;
    CHECK(same, "full keymap read matches keymap_entry");
    const unsigned q = UAKB_KEYCODE(1, 0);
    CHECK(all[KM_LAYER_UA * KEY_COUNT + q] == (0x0439u | KA_CAPS_FLAG), "UA й carries the Caps flag");
    CHECK(all[KM_LAYER_UA_SHIFT * KEY_COUNT + q] == 0x0419u, "UA+Shift Й, no flag in shifted layers");
    CHECK(all[KM_LAYER_EN * KEY_COUNT + UAKB_KEYCODE(0, 1)] == '1', "digits have no Caps flag");
    CHECK(all[KM_LAYER_FN * KEY_COUNT + UAKB_KEYCODE(1, 6)] == (0x0491u | KA_CAPS_FLAG), "Fn ґ is a letter");
    CHECK(all[KM_LAYER_EN * KEY_COUNT + POS_SHIFT] == KA_MOD(UAKB_MOD_SHIFT), "Shift position");
    CHECK(all[KM_LAYER_UA * KEY_COUNT + UAKB_KEYCODE(4, 4)] == KA_NONE, "no switch at r4 c4");
    CHECK(read_reg(UAKB_REG_KM_LAYER) == 6 && read_reg(UAKB_REG_KM_POS) == 0, "cursor ran past the last layer");

    kact_t two[2];
    km_read(0, 59, two, 2);                   /* cursor wraps to the next layer */
    CHECK(two[0] == keymap_entry(0, 59) && two[1] == keymap_entry(1, 0), "read wraps from key 59 to the next layer");
    km_read(9, 0, two, 1);
    CHECK(two[0] == 0, "bad layer reads 0");

    /* a second read without setting the cursor continues where the first one stopped */
    kact_t one[1];
    km_read(2, 10, one, 1);
    app_i2c_read_begin(&A);
    kact_t next = 0;
    for (unsigned b = 0; b < 4; b++) next |= (kact_t)app_i2c_read_byte(&A) << (8 * b);
    (void)app_i2c_read_byte(&A);
    app_i2c_end(&A, true, 1);
    CHECK(one[0] == keymap_entry(2, 10) && next == keymap_entry(2, 11), "reads continue byte-exact");
}

static void test_keymap_save(void)
{
    reset();
    fake_fail = 0;
    edit();
    /* EN q -> ą / Ą (Polish), Caps flag set by the host; EN w -> F5; UA ' -> nothing */
    const kact_t q[1] = { 0x0105u | KA_CAPS_FLAG }, Q[1] = { 0x0104u };
    const kact_t w[1] = { KA_SPECIAL(UAKB_SP_F1 + 4) }, none[1] = { KA_NONE };
    km_write(KM_LAYER_EN, UAKB_KEYCODE(1, 0), q, 1);
    km_write(KM_LAYER_EN_SHIFT, UAKB_KEYCODE(1, 0), Q, 1);
    km_write(KM_LAYER_EN, UAKB_KEYCODE(1, 1), w, 1);
    km_write(KM_LAYER_UA, UAKB_KEYCODE(0, 0), none, 1);
    /* fixed positions: accepted on the wire, ignored by the keyboard */
    const kact_t x[1] = { 'x' };
    km_write(KM_LAYER_EN, POS_SHIFT, x, 1);
    km_write(KM_LAYER_UA, POS_LANG, x, 1);
    CHECK(keymap_entry(KM_LAYER_EN, UAKB_KEYCODE(1, 0)) == ('q' | KA_CAPS_FLAG), "edits do not apply before save");
    command(UAKB_CMD_KM_SAVE, 0);
    CHECK(A.km_request == KM_REQ_NONE, "save needs the confirm byte");
    save();
    CHECK(read_reg(UAKB_REG_KEYMAP) == UAKB_KM_CUSTOM, "saved: user keymap active, no error");
    CHECK(fake_writes == 1 && keymap_image_valid(&fake_flash), "one valid image written");

    reset_keep_keymap();
    A.lang_ua = 0;
    check_text("EN user", 1, 0, 0, "ą");
    check_text("EN user", 1, 0, K(3, 0), "Ą");
    check_text("EN user", 2, 0, 0, "a");                  /* untouched keys keep the built-in */
    check_special(K(1, 1), UAKB_SP_F1 + 4, "EN w -> F5");
    check_text("EN user", 1, 2, K(3, 0), "E");            /* Shift still works */
    A.caps = 1;
    check_text("EN user caps", 1, 0, 0, "Ą");
    check_text("EN user caps", 1, 0, K(3, 0), "ą");
    A.caps = 0;
    tap(K(4, 3));                                         /* language key still switches */
    CHECK(A.lang_ua == 1, "language key is fixed");
    drain();
    tap(K(0, 0));
    uint8_t ev[8];
    CHECK(!read_event(ev), "UA apostrophe key now does nothing");

    /* the stored image survives a restart */
    keymap_use(NULL);
    app_init(&A);
    app_keymap_attach(&A, &fake_flash);
    CHECK(read_reg(UAKB_REG_KEYMAP) == UAKB_KM_CUSTOM, "attach finds the stored keymap");
    CHECK(keymap_entry(KM_LAYER_EN, UAKB_KEYCODE(1, 0)) == (0x0105u | KA_CAPS_FLAG), "attached keymap");
    kact_t back[1];
    km_read(KM_LAYER_EN, UAKB_KEYCODE(1, 0), back, 1);
    CHECK(back[0] == (0x0105u | KA_CAPS_FLAG), "read back over I2C");

    /* a corrupted page is ignored */
    fake_flash.act[5] ^= 1u;
    app_keymap_attach(&A, &fake_flash);
    CHECK(read_reg(UAKB_REG_KEYMAP) == 0 && !keymap_is_custom(), "bad CRC: built-in keymap");
    fake_flash.act[5] ^= 1u;
    app_keymap_attach(&A, &fake_flash);
    CHECK(keymap_is_custom(), "good again");

    /* back to the built-in keymap */
    command(UAKB_CMD_KM_DEFAULT, 1);
    CHECK(read_reg(UAKB_REG_KEYMAP) & UAKB_KM_BUSY, "busy until the main loop runs");
    app_service(&A);
    CHECK(read_reg(UAKB_REG_KEYMAP) == 0 && fake_flash.magic == 0xFFFFFFFFu, "default: page erased");
    check_layers(1);
}

static void test_keymap_refused(void)
{
    const kact_t bad[] = {
        KA_MOD(UAKB_MOD_CTRL), KA_SPECIAL(UAKB_SP_LANG), KA_SPECIAL(UAKB_SP_CAPS), KA_SPECIAL(UAKB_SP_LIGHT),
        KA_SPECIAL(0x09), KA_SPECIAL(UAKB_SP_F1 + 12), 0xD800u, 0xDFFFu, 0x110000u, 0x08000041u,
    };
    for (unsigned k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) {
        reset();
        fake_writes = 0;
        edit();
        km_write(KM_LAYER_UA, UAKB_KEYCODE(2, 3), &bad[k], 1);
        save();
        CHECK(read_reg(UAKB_REG_KEYMAP) == UAKB_KM_ERROR && fake_writes == 0,
              "action 0x%08x refused without touching flash", (unsigned)bad[k]);
        CHECK(keymap_entry(KM_LAYER_UA, UAKB_KEYCODE(2, 3)) == (0x0430u | KA_CAPS_FLAG), "keymap unchanged");
    }
    const kact_t good[] = { 0x10FFFFu, 0x1F600u, KA_APOS, KA_SPECIAL(UAKB_SP_PGDN), KA_SPECIAL(UAKB_SP_F1 + 11), 0x1Bu };
    for (unsigned k = 0; k < sizeof(good) / sizeof(good[0]); k++)
        CHECK(keymap_action_allowed(good[k]), "action 0x%08x allowed", (unsigned)good[k]);

    /* a failed flash write leaves the built-in keymap, never a half-written one */
    reset();
    edit();
    save();
    CHECK(keymap_is_custom(), "saved");
    fake_fail = 1;
    save();
    fake_fail = 0;
    CHECK(read_reg(UAKB_REG_KEYMAP) == UAKB_KM_ERROR && !keymap_is_custom(), "write failed: built-in, error set");
    fake_fail = 2;
    save();
    fake_fail = 0;
    CHECK(read_reg(UAKB_REG_KEYMAP) == UAKB_KM_ERROR && !keymap_is_custom(), "verify failed: built-in, error set");

    /* writes are ignored while a save is waiting */
    reset();
    edit();
    command(UAKB_CMD_KM_SAVE, 1);
    const kact_t z[1] = { 'z' };
    km_write(KM_LAYER_EN, UAKB_KEYCODE(1, 0), z, 1);
    app_service(&A);
    CHECK(keymap_entry(KM_LAYER_EN, UAKB_KEYCODE(1, 0)) == ('q' | KA_CAPS_FLAG), "write during busy ignored");
    CHECK(read_reg(UAKB_REG_KEYMAP) == UAKB_KM_CUSTOM, "saved what was there before");

    /* a user keymap equal to the built-in one types exactly the same */
    check_layers(1);
    keymap_use(NULL);
}

static void check_special(uint64_t keys, uint8_t code, const char *what)
{
    tap(keys);
    uint8_t ev[8];
    int got = read_event(ev);
    CHECK(got && ev[4] == 0 && ev[5] == code, "%s: got=%d b4=%u b5=0x%02x want 0x%02x", what, got, ev[4], ev[5], code);
    drain();
}

static void test_specials(void)
{
    reset();
    check_special(K(3, 10), UAKB_SP_UP, "Up");
    check_special(K(4, 9), UAKB_SP_LEFT, "Left");
    check_special(K(4, 10), UAKB_SP_DOWN, "Down");
    check_special(K(4, 11), UAKB_SP_RIGHT, "Right");
    check_special(K(4, 0) | K(3, 10), UAKB_SP_PGUP, "Fn+Up=PgUp");
    check_special(K(4, 0) | K(4, 9), UAKB_SP_HOME, "Fn+Left=Home");
    check_special(K(4, 0) | K(4, 10), UAKB_SP_PGDN, "Fn+Down=PgDn");
    check_special(K(4, 0) | K(4, 11), UAKB_SP_END, "Fn+Right=End");
    for (int n = 1; n <= 10; n++)
        check_special(K(4, 0) | K(0, n), (uint8_t)(UAKB_SP_F1 + n - 1), "Fn+digit=F1..F10");
    check_special(K(4, 0) | K(2, 11), UAKB_SP_F1 + 10, "Fn+Enter=F11");
    check_special(K(4, 0) | K(4, 1), UAKB_SP_F1 + 11, "Fn+Ctrl=F12");
    /* Fn+Shift+Г = Ґ */
    A.lang_ua = 1;
    check_text("Fn+Shift", 1, 6, K(4, 0) | K(3, 0), "Ґ");
    check_text("Fn+Shift", 1, 11, K(4, 0) | K(3, 0), "|");
    CHECK(A.caps == 0, "Fn+Shift+key must not toggle Caps");
    /* modifiers pressed in the same millisecond as the key still apply */
    run(K(4, 0) | K(0, 1), 10); run(0, 20);
    uint8_t ev[8];
    read_event(ev);
    CHECK(ev[4] == 0 && ev[5] == UAKB_SP_F1, "simultaneous Fn+1 = F1");
    drain();
    /* Shift released while a letter is still held: next letter is lower case */
    run(K(3, 0) | K(1, 0), 10); run(K(1, 0), 10); run(K(1, 0) | K(1, 1), 10); run(0, 20);
    read_event(ev); CHECK(ev[4] == 0xD0 && ev[5] == 0x99, "Shift+й = Й");
    read_event(ev); CHECK(ev[4] == 0xD1 && ev[5] == 0x86, "then ц lower case");
    drain();
}

static void test_lang_caps_light(void)
{
    reset();
    CHECK(read_reg(UAKB_REG_LANG) == 1, "default language must be UA");
    check_special(K(4, 3), UAKB_SP_LANG, "Lang key");
    CHECK(A.lang_ua == 0, "lang toggled to EN");
    check_text("EN after toggle", 1, 0, 0, "q");
    write_reg(UAKB_REG_LANG, 1);
    check_text("UA via register", 1, 0, 0, "й");

    check_special(K(4, 0) | K(3, 0), UAKB_SP_CAPS, "Fn+Shift=Caps");
    CHECK(A.caps == 1, "caps on");
    CHECK(read_reg(UAKB_REG_STATUS) & UAKB_STATUS_CAPS, "STATUS shows caps");
    check_text("caps", 1, 0, 0, "Й");
    check_text("caps+shift", 1, 0, K(3, 0), "й");
    check_text("caps digit", 0, 1, 0, "1");                 /* caps does not affect digits */
    check_text("caps ʼ", 0, 0, 0, "ʼ");
    A.lang_ua = 0;
    check_text("caps EN", 2, 0, 0, "A");
    check_text("caps EN ;", 2, 9, 0, ";");                  /* not a letter */
    A.lang_ua = 1; A.caps = 0;

    check_special(K(4, 0) | K(4, 3), UAKB_SP_LIGHT, "Fn+UA tap = Light");
    CHECK(read_reg(UAKB_REG_BACKLIGHT) == 128, "tap from off: on at the default level (128), got %u", read_reg(UAKB_REG_BACKLIGHT));
    check_special(K(4, 0) | K(4, 3), UAKB_SP_LIGHT, "Light tap 2");
    CHECK(read_reg(UAKB_REG_BACKLIGHT) == 0, "second tap: off");
    CHECK(A.lang_ua == 1, "Fn+UA does not switch the language");
}

/* hold the keys for ms milliseconds, recording the backlight duty every millisecond */
static uint8_t trace[4000];
static int events_during;
static void hold_keys(uint64_t keys, unsigned ms_)
{
    events_during = 0;
    for (unsigned i = 0; i < ms_; i++) {
        app_tick(&A, keys, now++);
        trace[i] = A.backlight;
    }
    events_during = fifo_count(&A.fifo);
}

static void test_backlight_hold(void)
{
    const uint64_t FL = K(4, 0) | K(4, 3);
    uint8_t ev[8];
    reset();

    /* 1. hold from off: nothing for 400 ms, then a monotonic ramp 1 .. 255 in ~2 s, then it stays */
    hold_keys(FL, 3200);
    CHECK(events_during == 0, "no event while the key is held (%d)", events_during);
    CHECK(trace[5 + 398] == 0, "still off just before 400 ms");
    CHECK(trace[5 + 401] == 1, "ramp starts at the lowest level (duty 1), got %u", trace[5 + 401]);
    int distinct = 1, mono = 1;
    for (int i = 1; i < 3200; i++) {
        if (trace[i] < trace[i - 1]) mono = 0;
        if (trace[i] != trace[i - 1]) distinct++;
    }
    CHECK(mono, "ramp up never steps down");
    CHECK(distinct == 64, "0 + 63 brightness levels seen, got %d", distinct);
    int t255 = -1;
    for (int i = 0; i < 3200; i++) if (trace[i] == 255 && t255 < 0) t255 = i;
    CHECK(t255 > 2350 && t255 < 2450, "full brightness ~2 s after the ramp starts (at %d ms)", t255);
    CHECK(trace[3199] == 255, "stays at 255 while still held");
    run(0, 20);
    CHECK(read_event(ev) && ev[5] == UAKB_SP_LIGHT, "one Light event on release");
    CHECK(!read_event(ev), "only one event");
    CHECK(read_reg(UAKB_REG_BACKLIGHT) == 255, "255 kept after release");

    /* 2. the next hold goes the other way and stops at the lowest level, never off */
    hold_keys(FL, 3200);
    mono = 1;
    for (int i = 1; i < 3200; i++) if (trace[i] > trace[i - 1]) mono = 0;
    CHECK(mono, "second hold only dims");
    CHECK(trace[3199] == 1, "dimming stops at duty 1, not off (got %u)", trace[3199]);
    run(0, 20); drain();

    /* 3. tap = off, tap = back on at the remembered (lowest) level */
    tap(FL); drain();
    CHECK(A.backlight == 0, "tap: off");
    tap(FL); drain();
    CHECK(A.backlight == 1, "tap: on at the remembered level 1, got %u", A.backlight);

    /* 4. third hold brightens again; a short hold (< 400 ms) is a tap */
    hold_keys(FL, 400 + 5 + 32 * 10 + 10);
    CHECK(A.backlight > 1 && A.backlight <= 16, "brightens from 1 (got %u)", A.backlight);
    run(0, 20); drain();
    hold_keys(FL, 300);
    run(0, 20); drain();
    CHECK(A.backlight == 0, "a 300 ms press is a tap (off)");

    /* 5. host write: the key continues from the host value */
    write_reg(UAKB_REG_BACKLIGHT, 100);
    CHECK(A.backlight == 100, "host write applied as is");
    tap(FL); drain();
    CHECK(A.backlight == 0, "tap after host write: off");
    tap(FL); drain();
    CHECK(A.backlight == 99, "back on at the level closest to 100 (99), got %u", A.backlight);
    write_reg(UAKB_REG_BACKLIGHT, 0);
    tap(FL); drain();
    CHECK(A.backlight == 99, "host off keeps the remembered level");

    /* 6. busy while held (no Stop), the hold does not auto-repeat */
    write_reg(UAKB_REG_CONFIG, UAKB_CFG_DEFAULT | UAKB_CFG_REPEAT);
    hold_keys(FL, 1500);
    CHECK(app_busy(&A), "busy while the backlight key is held");
    CHECK(events_during == 0, "no repeat events from the backlight key");
    run(0, 20); drain();

    /* 7. the language key alone still switches the language, untouched by the hold logic */
    tap(K(4, 3)); drain();
    CHECK(A.lang_ua == 0, "UA key alone: language");
    CHECK(A.bl_hold_pos == -1, "no backlight hold pending");
}

static void test_apostrophe(void)
{
    reset();
    check_text("apos default", 0, 0, 0, "ʼ");
    write_reg(UAKB_REG_CONFIG, UAKB_CFG_DEFAULT | UAKB_CFG_APOS_ASCII);
    check_text("apos ascii", 0, 0, 0, "'");
    check_text("₴ unaffected", 0, 0, K(3, 0), "₴");
}

static void test_modifiers_in_event(void)
{
    reset();
    tap(K(4, 1) | K(1, 0));                     /* Ctrl + й */
    uint8_t ev[8];
    read_event(ev);
    CHECK(ev[2] == UAKB_MOD_CTRL, "Ctrl bit in event, got 0x%02x", ev[2]);
    CHECK(ev[3] == UAKB_STATE_LANG_UA, "state byte UA");
    drain();
    tap(K(4, 1));                               /* modifier alone: no event */
    CHECK(fifo_count(&A.fifo) == 0, "modifier alone must not produce an event");
}

static void test_debounce(void)
{
    reset();
    run(K(1, 0), DEBOUNCE_MS - 1);
    run(0, 20);
    CHECK(fifo_count(&A.fifo) == 0, "glitch of %u ms must be ignored", DEBOUNCE_MS - 1);
    run(K(1, 0), DEBOUNCE_MS);
    CHECK(fifo_count(&A.fifo) == 1, "press after %u ms registered", DEBOUNCE_MS);
    /* bouncing release: 2 ms open, 1 ms closed, then open */
    run(0, 2); run(K(1, 0), 1); run(0, 20);
    CHECK(fifo_count(&A.fifo) == 1, "bounce on release must not create a second press");
}

/* Space is two switches in parallel under one long cap. Holding one half and pressing the other rocks the cap
 * and opens both switches for a few ms: that must not become release + press. */
static void test_space_rocking(void)
{
    const uint64_t SP = K(4, 5);
    uint8_t ev[8];
    reset();
    write_reg(UAKB_REG_CONFIG, UAKB_CFG_DEFAULT | UAKB_CFG_RELEASES);
    run(SP, DEBOUNCE_MS);
    CHECK(fifo_count(&A.fifo) == 1, "space press counts after %u ms, as every key", DEBOUNCE_MS);
    run(SP, 300);
    for (unsigned gap = 1; gap < 30; gap += 3) {                   /* rocking gaps 1 .. 28 ms */
        run(0, gap); run(SP, 40);
    }
    run(SP, 400);                                                   /* held 300 + ~740 ms in all: repeats */
    unsigned presses = 0, releases = 0, repeats = 0;
    while (fifo_count(&A.fifo)) {
        read_event(ev);
        presses += ev[0] == UAKB_EV_PRESS; releases += ev[0] == UAKB_EV_RELEASE; repeats += ev[0] == UAKB_EV_REPEAT;
    }
    CHECK(presses == 1 && releases == 0, "rocking gaps under %u ms: one press, no release (got %u / %u)", SPACE_RELEASE_MS, presses, releases);
    CHECK(repeats >= 10, "auto-repeat keeps running through the rocking (got %u)", repeats);
    /* a real release: 30 ms open, nothing at all before it (no repeat after the finger lifted) */
    drain();
    run(0, SPACE_RELEASE_MS - 1);
    CHECK(fifo_count(&A.fifo) == 0, "nothing in the %u ms before the release counts (got %u events)", SPACE_RELEASE_MS, fifo_count(&A.fifo));
    run(0, 1);
    read_event(ev);
    CHECK(fifo_count(&A.fifo) == 0 && ev[0] == UAKB_EV_RELEASE && ev[1] == UAKB_KEYCODE(4, 5), "release at %u ms", SPACE_RELEASE_MS);
    /* every release moment over a whole repeat period, at the default and the fastest rate: no repeat after lifting */
    for (unsigned rate = 1; rate <= UAKB_REPEAT_RATE_DEFAULT; rate += UAKB_REPEAT_RATE_DEFAULT - 1) {
        write_reg(UAKB_REG_REPEAT_RATE, (uint8_t)rate);
        unsigned late = 0;
        for (unsigned held = 520; held < 620; held++) {
            drain();
            run(SP, held);
            drain();
            run(0, SPACE_RELEASE_MS + 5);
            while (fifo_count(&A.fifo)) { read_event(ev); late += ev[0] == UAKB_EV_REPEAT; }
            run(0, 20);
        }
        CHECK(late == 0, "rate %u0 ms: no repeat after Space is lifted, 100 release moments (got %u)", rate, late);
        late = 0;
        for (unsigned held = 520; held < 620; held++) {               /* same for a letter (5 ms release) */
            drain();
            run(K(1, 1), held);
            drain();
            run(0, DEBOUNCE_MS + 5);
            while (fifo_count(&A.fifo)) { read_event(ev); late += ev[0] == UAKB_EV_REPEAT; }
            run(0, 20);
        }
        CHECK(late == 0, "rate %u0 ms: no repeat after a letter is lifted (got %u)", rate, late);
    }
    write_reg(UAKB_REG_REPEAT_RATE, UAKB_REPEAT_RATE_DEFAULT);
    drain();
    /* typing space twice fast (60 ms up between) still gives two spaces */
    run(SP, 60); run(0, 60); run(SP, 60); run(0, 60);
    presses = 0;
    while (fifo_count(&A.fifo)) { read_event(ev); presses += ev[0] == UAKB_EV_PRESS; }
    CHECK(presses == 2, "two fast space taps = two spaces (got %u)", presses);
    /* other keys are unchanged: a 6 ms gap on a letter is a release + a new press */
    run(K(1, 1), 40); run(0, DEBOUNCE_MS + 1); run(K(1, 1), 40); run(0, 40);
    presses = 0;
    while (fifo_count(&A.fifo)) { read_event(ev); presses += ev[0] == UAKB_EV_PRESS; }
    CHECK(presses == 2, "letter keys keep the 5 ms release (got %u)", presses);
    write_reg(UAKB_REG_CONFIG, UAKB_CFG_DEFAULT);
}

static void test_repeat_and_release(void)
{
    reset();
    run(K(1, 0), DEBOUNCE_MS);                  /* press registered at t0 */
    CHECK(fifo_count(&A.fifo) == 1, "press");
    run(K(1, 0), 500 - 1);
    CHECK(fifo_count(&A.fifo) == 1, "no repeat before 500 ms");
    run(K(1, 0), 1);
    CHECK(fifo_count(&A.fifo) == 2, "first repeat at 500 ms");
    run(K(1, 0), 50);
    CHECK(fifo_count(&A.fifo) == 3, "next repeat 50 ms later");
    uint8_t ev[8];
    read_event(ev); CHECK(ev[0] == UAKB_EV_PRESS, "type press");
    read_event(ev); CHECK(ev[0] == UAKB_EV_REPEAT, "type repeat");
    drain();
    run(0, 20);
    CHECK(fifo_count(&A.fifo) == 0, "no release events by default");

    write_reg(UAKB_REG_CONFIG, UAKB_CFG_DEFAULT | UAKB_CFG_RELEASES);
    tap(K(1, 0));
    read_event(ev); CHECK(ev[0] == UAKB_EV_PRESS, "press");
    read_event(ev); CHECK(ev[0] == UAKB_EV_RELEASE && ev[1] == UAKB_KEYCODE(1, 0), "release reported");
    drain();

    write_reg(UAKB_REG_CONFIG, UAKB_CFG_INT_EN);         /* repeat off */
    run(K(1, 1), 1000); run(0, 20);
    CHECK(fifo_count(&A.fifo) == 1, "repeat disabled: only one event");
    drain();
    /* lang key must never repeat */
    write_reg(UAKB_REG_CONFIG, UAKB_CFG_DEFAULT);
    run(K(4, 3), 1000); run(0, 20);
    CHECK(fifo_count(&A.fifo) == 1, "lang key does not repeat");
}

static void test_fifo_i2c_semantics(void)
{
    reset();
    for (int i = 0; i < 3; i++) tap(K(1, i));
    CHECK(read_reg(UAKB_REG_COUNT) == 3, "3 events queued");
    CHECK(app_int_asserted(&A), "INT asserted while events wait");

    /* partial read of 5 bytes must not pop anything */
    app_i2c_write_begin(&A); app_i2c_write_byte(&A, UAKB_REG_FIFO); app_i2c_end(&A, false, 0);
    app_i2c_read_begin(&A);
    for (int i = 0; i < 6; i++) (void)app_i2c_read_byte(&A);     /* 5 sent + 1 preloaded */
    app_i2c_end(&A, true, 1);
    CHECK(read_reg(UAKB_REG_COUNT) == 3, "partial read keeps the event");

    /* 16-byte burst pops exactly two events */
    app_i2c_write_begin(&A); app_i2c_write_byte(&A, UAKB_REG_FIFO); app_i2c_end(&A, false, 0);
    app_i2c_read_begin(&A);
    uint8_t buf[17];
    for (int i = 0; i < 17; i++) buf[i] = app_i2c_read_byte(&A);
    app_i2c_end(&A, true, 1);
    CHECK(buf[1] == UAKB_KEYCODE(1, 0) && buf[9] == UAKB_KEYCODE(1, 1), "burst returns oldest first");
    CHECK(read_reg(UAKB_REG_COUNT) == 1, "burst popped two");

    /* reading past the end returns zero events and pops only real ones */
    app_i2c_write_begin(&A); app_i2c_write_byte(&A, UAKB_REG_FIFO); app_i2c_end(&A, false, 0);
    app_i2c_read_begin(&A);
    for (int i = 0; i < 25; i++) buf[i % 17] = app_i2c_read_byte(&A);
    app_i2c_end(&A, true, 1);
    CHECK(read_reg(UAKB_REG_COUNT) == 0, "fifo empty");
    CHECK(!app_int_asserted(&A), "INT released when empty");

    /* overflow */
    for (unsigned i = 0; i < UAKB_FIFO_DEPTH + 3u; i++) tap(K(1, i % 12u));
    CHECK(read_reg(UAKB_REG_COUNT) == UAKB_FIFO_DEPTH, "fifo caps at depth");
    uint8_t st = read_reg(UAKB_REG_STATUS);
    CHECK(st & UAKB_STATUS_OVERFLOW, "overflow flagged");
    CHECK(!(read_reg(UAKB_REG_STATUS) & UAKB_STATUS_OVERFLOW), "overflow cleared after read");
    for (unsigned i = 0; i < UAKB_FIFO_DEPTH + 1u; i++) tap(K(1, i % 12u));
    (void)read_reg(UAKB_REG_VER_MINOR);        /* preloads STATUS, which is never sent */
    CHECK(read_reg(UAKB_REG_STATUS) & UAKB_STATUS_OVERFLOW, "overflow survives a preloaded, unsent STATUS byte");
    CHECK(!(read_reg(UAKB_REG_STATUS) & UAKB_STATUS_OVERFLOW), "and is cleared by the read that sent it");
    app_i2c_write_begin(&A); app_i2c_write_byte(&A, UAKB_REG_COMMAND); app_i2c_write_byte(&A, UAKB_CMD_CLEAR_FIFO);
    app_i2c_end(&A, false, 0);

    /* clear command */
    app_i2c_write_begin(&A); app_i2c_write_byte(&A, UAKB_REG_COMMAND); app_i2c_write_byte(&A, UAKB_CMD_CLEAR_FIFO);
    app_i2c_end(&A, false, 0);
    CHECK(read_reg(UAKB_REG_COUNT) == 0, "clear fifo command");

    /* INT disabled */
    write_reg(UAKB_REG_CONFIG, UAKB_CFG_DEFAULT & ~UAKB_CFG_INT_EN);
    tap(K(1, 0));
    CHECK(!app_int_asserted(&A), "INT stays released when disabled");
}

static void test_registers(void)
{
    reset();
    CHECK(read_reg(UAKB_REG_ID) == UAKB_ID, "ID");
    CHECK(read_reg(UAKB_REG_VER_MAJOR) == UAKB_VERSION_MAJOR, "version major");
    CHECK(read_reg(UAKB_REG_CONFIG) == UAKB_CFG_DEFAULT, "config default 0x%02x", read_reg(UAKB_REG_CONFIG));
    CHECK(read_reg(UAKB_REG_REPEAT_DELAY) == 50 && read_reg(UAKB_REG_REPEAT_RATE) == 5, "repeat defaults");
    /* auto-increment burst read 0x00..0x04 */
    app_i2c_write_begin(&A); app_i2c_write_byte(&A, 0x00); app_i2c_end(&A, false, 0);
    app_i2c_read_begin(&A);
    uint8_t b[6];
    for (int i = 0; i < 6; i++) b[i] = app_i2c_read_byte(&A);
    app_i2c_end(&A, true, 1);
    CHECK(b[0] == UAKB_ID && b[1] == UAKB_VERSION_MAJOR && b[2] == UAKB_VERSION_MINOR && b[4] == 0, "burst register read");
    /* burst write CONFIG, DELAY, RATE */
    app_i2c_write_begin(&A); app_i2c_write_byte(&A, UAKB_REG_CONFIG);
    app_i2c_write_byte(&A, 0xFF); app_i2c_write_byte(&A, 30); app_i2c_write_byte(&A, 0);
    app_i2c_end(&A, false, 0);
    CHECK(read_reg(UAKB_REG_CONFIG) == 0x1F, "config masks unknown bits");
    CHECK(read_reg(UAKB_REG_REPEAT_DELAY) == 30, "delay written");
    CHECK(read_reg(UAKB_REG_REPEAT_RATE) == 1, "rate 0 clamps to 1");
    write_reg(UAKB_REG_LED, 7);
    CHECK(read_reg(UAKB_REG_LED) == UAKB_LED_AUTO, "invalid LED mode ignored");
    write_reg(UAKB_REG_LED, UAKB_LED_ON);
    CHECK(read_reg(UAKB_REG_LED) == UAKB_LED_ON, "LED mode on");
    write_reg(UAKB_REG_ID, 0x00);
    CHECK(read_reg(UAKB_REG_ID) == UAKB_ID, "read-only register unchanged");

    /* destructive commands need confirmation */
    app_i2c_write_begin(&A); app_i2c_write_byte(&A, UAKB_REG_COMMAND); app_i2c_write_byte(&A, UAKB_CMD_BOOTLOADER);
    app_i2c_end(&A, false, 0);
    CHECK(A.pending == PENDING_NONE, "bootloader without confirm ignored");
    app_i2c_write_begin(&A); app_i2c_write_byte(&A, UAKB_REG_COMMAND); app_i2c_write_byte(&A, UAKB_CMD_BOOTLOADER);
    app_i2c_write_byte(&A, UAKB_CMD_CONFIRM); app_i2c_end(&A, false, 0);
    CHECK(A.pending == PENDING_BOOTLOADER, "bootloader with confirm");
    A.pending = PENDING_NONE;
    app_i2c_write_begin(&A); app_i2c_write_byte(&A, UAKB_REG_COMMAND); app_i2c_write_byte(&A, UAKB_CMD_RESET);
    app_i2c_write_byte(&A, UAKB_CMD_CONFIRM); app_i2c_end(&A, false, 0);
    CHECK(A.pending == PENDING_RESET, "reset with confirm");
}

static void test_utf8(void)
{
    uint8_t o[4];
    CHECK(utf8_encode(0x41, o) == 1 && o[0] == 0x41, "ascii");
    CHECK(utf8_encode(0x0439, o) == 2 && o[0] == 0xD0 && o[1] == 0xB9, "й");
    CHECK(utf8_encode(0x20B4, o) == 3 && o[0] == 0xE2 && o[1] == 0x82 && o[2] == 0xB4, "₴");
    CHECK(utf8_encode(0x1F600, o) == 4 && o[0] == 0xF0, "4-byte");
    CHECK(utf8_encode(0xD800, o) == 0, "surrogate rejected");
    CHECK(utf8_encode(0x110000, o) == 0, "out of range rejected");
}

static void test_busy(void)
{
    reset();
    CHECK(!app_busy(&A), "idle");
    run(K(1, 0), 2);
    CHECK(app_busy(&A), "busy while debouncing");
    run(K(1, 0), 10);
    CHECK(app_busy(&A), "busy while key held");
    run(0, 10);
    CHECK(!app_busy(&A), "idle after release");
}

/* The example events printed in docs/PROTOCOL.md, byte for byte. */
static void expect_bytes(const char *what, const uint8_t want[8])
{
    uint8_t ev[8];
    int got = read_event(ev);
    CHECK(got && memcmp(ev, want, 8) == 0,
          "doc example %s: got %02x %02x %02x %02x %02x %02x %02x %02x", what,
          ev[0], ev[1], ev[2], ev[3], ev[4], ev[5], ev[6], ev[7]);
}

static void test_doc_examples(void)
{
    reset();
    tap(K(1, 1));
    expect_bytes("ц", (const uint8_t[8]){ 0x01, 0x0D, 0x00, 0x01, 0xD1, 0x86, 0, 0 });
    A.lang_ua = 0;
    tap(K(3, 0) | K(3, 5));
    expect_bytes("Shift+B", (const uint8_t[8]){ 0x01, 0x29, 0x01, 0x00, 0x42, 0, 0, 0 });
    A.lang_ua = 1;
    tap(K(4, 3));
    expect_bytes("lang", (const uint8_t[8]){ 0x01, 0x33, 0x00, 0x00, 0x00, 0x20, 0, 0 });
    A.lang_ua = 1;
    run(K(0, 11), DEBOUNCE_MS + 500); run(0, 20);
    uint8_t ev[8];
    read_event(ev);
    expect_bytes("Bksp repeat", (const uint8_t[8]){ 0x03, 0x0B, 0x00, 0x01, 0x08, 0, 0, 0 });
    drain();
    tap(K(4, 1) | K(4, 9));
    expect_bytes("Ctrl+Left", (const uint8_t[8]){ 0x01, 0x39, 0x02, 0x01, 0x00, 0x03, 0, 0 });

    /* a read without a new pointer write starts again at the same register */
    write_reg(UAKB_REG_ID, 0x55);                 /* read-only: ignored, pointer moves to 0x01 */
    CHECK(A.ptr == UAKB_REG_VER_MAJOR, "write to read-only register still advances the pointer");
    app_i2c_write_begin(&A);
    app_i2c_write_byte(&A, UAKB_REG_ID);          /* pointer only */
    app_i2c_end(&A, false, 0);
    app_i2c_read_begin(&A);
    uint8_t a = app_i2c_read_byte(&A);
    app_i2c_end(&A, true, 0);
    app_i2c_read_begin(&A);
    uint8_t b = app_i2c_read_byte(&A);
    app_i2c_end(&A, true, 0);
    CHECK(a == UAKB_ID && b == UAKB_ID, "repeated reads start at the same register (%02x %02x)", a, b);
}

int main(void)
{
    test_doc_examples();
    test_utf8();
    test_layers();
    test_keymap_read();
    test_keymap_save();
    test_keymap_refused();
    test_specials();
    test_lang_caps_light();
    test_backlight_hold();
    test_apostrophe();
    test_modifiers_in_event();
    test_debounce();
    test_space_rocking();
    test_repeat_and_release();
    test_fifo_i2c_semantics();
    test_registers();
    test_busy();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
