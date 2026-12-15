/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "choppah/pack/pack.h"

static inline uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static inline uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }

/* META, the JSON details of a .chpk. 0: not what it should be */
int chpk_meta(chpk_t *pack, const uint8_t *json, uint32_t len);
void chpk_name(char *out, uint32_t cap, const uint8_t *s, uint32_t len);   /* as a device shows it */
void chpk_break_defaults(chpk_break_t *b);
extern const chpk_theme_t CHPK_AMBER;
