/* SPDX-FileCopyrightText: 2026 BFU Electronics LTD
 * SPDX-License-Identifier: Apache-2.0 */
/*
 * User keymap storage: the last 2 KB flash page, page 15 at 0x08007800. The linker script
 * ends the firmware before this page, and firmware updates erase pages 0..14 only.
 */
#include "hw.h"

#define FLASH_PAGE_SIZE_BYTES 2048u
#define KM_PAGE             15u
#define KM_ADDR             (FLASH_BASE + KM_PAGE * FLASH_PAGE_SIZE_BYTES)
#define FLASH_KEY1          0x45670123u
#define FLASH_KEY2          0xCDEF89ABu
#define FLASH_ERRORS        (FLASH_SR_OPERR | FLASH_SR_PROGERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR | \
                             FLASH_SR_SIZERR | FLASH_SR_PGSERR | FLASH_SR_MISERR | FLASH_SR_FASTERR)

_Static_assert(sizeof(keymap_image_t) % 8u == 0u, "flash is programmed in double words");
_Static_assert(sizeof(keymap_image_t) <= FLASH_PAGE_SIZE_BYTES, "keymap must fit one page");

const keymap_image_t *flash_keymap(void)
{
    return (const keymap_image_t *)KM_ADDR;
}

static bool flash_wait(void)
{
    while (FLASH->SR & (FLASH_SR_BSY1 | FLASH_SR_CFGBSY)) {
    }
    return (FLASH->SR & FLASH_ERRORS) == 0u;
}

static void flash_unlock(void)
{
    if (FLASH->CR & FLASH_CR_LOCK) {
        FLASH->KEYR = FLASH_KEY1;
        FLASH->KEYR = FLASH_KEY2;
    }
}

static bool page_blank(void)
{
    const volatile uint32_t *p = (const volatile uint32_t *)KM_ADDR;
    for (unsigned i = 0; i < FLASH_PAGE_SIZE_BYTES / 4u; i++) {
        if (p[i] != 0xFFFFFFFFu) {
            return false;
        }
    }
    return true;
}

bool app_keymap_erase(void)
{
    if (page_blank()) {
        return true;
    }
    flash_unlock();
    (void)flash_wait();
    FLASH->SR = FLASH_ERRORS;                               /* clear old error flags */
    FLASH->CR = (FLASH->CR & ~(FLASH_CR_PNB_Msk | FLASH_CR_PG | FLASH_CR_MER1)) |
                FLASH_CR_PER | (KM_PAGE << FLASH_CR_PNB_Pos);
    FLASH->CR |= FLASH_CR_STRT;                             /* code fetches stall ~22 ms */
    bool ok = flash_wait();
    FLASH->CR &= ~(FLASH_CR_PER | FLASH_CR_PNB_Msk);
    FLASH->CR |= FLASH_CR_LOCK;
    return ok && page_blank();
}

const keymap_image_t *app_keymap_write(const keymap_image_t *img)
{
    if (!app_keymap_erase()) {
        return NULL;
    }
    const uint32_t *src = (const uint32_t *)(const void *)img;
    volatile uint32_t *dst = (volatile uint32_t *)KM_ADDR;
    bool ok = true;

    flash_unlock();
    FLASH->SR = FLASH_ERRORS;
    FLASH->CR |= FLASH_CR_PG;
    for (unsigned i = 0; ok && i < sizeof(*img) / 4u; i += 2u) {
        app_lock();                                         /* both words back to back */
        dst[i] = src[i];
        dst[i + 1u] = src[i + 1u];
        ok = flash_wait();
        app_unlock();
    }
    FLASH->CR &= ~FLASH_CR_PG;
    FLASH->CR |= FLASH_CR_LOCK;
    return ok ? flash_keymap() : NULL;
}
