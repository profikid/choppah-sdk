/* SPDX-License-Identifier: MPL-2.0 */
/* Legacy single-instance FX API facade. All work is delegated to context APIs. */
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"

void brk_fx_overload(void){
    brk_fx_overload_ctx(brk_fx_default_context_ptr);
}
uint32_t brk_fx_shed(void){
    return brk_fx_shed_ctx(brk_fx_default_context_ptr);
}
void brk_fx_watch(uint32_t slot){
    brk_fx_watch_ctx(brk_fx_default_context_ptr, slot);
}
void brk_fx_set_fxx(uint32_t slot, const brk_fxx_t *x){
    brk_fx_set_fxx_ctx(brk_fx_default_context_ptr, slot, x);
}
BRK_COLD void brk_fx_meter(uint32_t slot, brk_fx_meter_t *m){
    brk_fx_meter_ctx(brk_fx_default_context_ptr, slot, m);
}
void brk_fx_delay_buffer(int16_t *buf, uint32_t n){
    brk_fx_delay_buffer_ctx(brk_fx_default_context_ptr, buf, n);
}
void brk_fx_set_dub(uint32_t instance, const brk_dub_params_t *params){
    brk_fx_set_dub_ctx(brk_fx_default_context_ptr, instance, params);
}
int brk_fx_dub_available(uint32_t instance){
    return brk_fx_dub_available_ctx(brk_fx_default_context_ptr, instance);
}
float brk_fx_dub_level(uint32_t instance){
    return brk_fx_dub_level_ctx(brk_fx_default_context_ptr, instance);
}
float brk_fx_dub_capped_ms(uint32_t instance){
    return brk_fx_dub_capped_ms_ctx(brk_fx_default_context_ptr, instance);
}
void brk_fx_tempo(float bpm){
    brk_fx_tempo_ctx(brk_fx_default_context_ptr, bpm);
}
float brk_fx_dj_now(void){
    return brk_fx_dj_now_ctx(brk_fx_default_context_ptr);
}
BRK_COLD void brk_fx_init(void){
    brk_fx_init_ctx(brk_fx_default_context_ptr);
}
void brk_fx_set(const brk_fx_t *p){
    brk_fx_set_ctx(brk_fx_default_context_ptr, p);
}
void brk_fx_set_wet_override(float wet){
    brk_fx_set_wet_override_ctx(brk_fx_default_context_ptr, wet);
}
void brk_fx_set_ext(uint32_t k, const brk_fxslot_t *s){
    brk_fx_set_ext_ctx(brk_fx_default_context_ptr, k, s);
}
void brk_fx_hits(const uint16_t *soff, const uint8_t *sidx, uint32_t ns, const uint16_t *roff, const uint8_t *rbits,
                 uint32_t nr){
    brk_fx_hits_ctx(brk_fx_default_context_ptr, soff, sidx, ns, roff, rbits, nr);
}
void brk_fx_pad_buffer(void *mem){
    brk_fx_pad_buffer_ctx(brk_fx_default_context_ptr, mem);
}
void brk_fx_set_pad(uint32_t v, const brk_fxslot_t *s, uint32_t on){
    brk_fx_set_pad_ctx(brk_fx_default_context_ptr, v, s, on);
}
uint32_t brk_fx_pad_busy(void){
    return brk_fx_pad_busy_ctx(brk_fx_default_context_ptr);
}
void brk_fx_layer(const float *lay){
    brk_fx_layer_ctx(brk_fx_default_context_ptr, lay);
}
BRK_COLD void brk_fx_sources(const float *fills, const float *loops, const float *shots){
    brk_fx_sources_ctx(brk_fx_default_context_ptr, fills, loops, shots);
}
BRK_COLD void brk_fx_route(const uint8_t *at, const float *wet, uint32_t dj, float pads, float out){
    brk_fx_route_ctx(brk_fx_default_context_ptr, at, wet, dj, pads, out);
}
void brk_fx_set_mbc(uint32_t slot, const brk_mbc_t *m){
    brk_fx_set_mbc_ctx(brk_fx_default_context_ptr, slot, m);
}
BRK_COLD void brk_fx_mb_meter(uint32_t slot, float *gr, float *lvl){
    brk_fx_mb_meter_ctx(brk_fx_default_context_ptr, slot, gr, lvl);
}
void brk_fx_process(const float *in, const float *thru, const float *echo, const float *verb, const float *post,
                    float *l, float *r, uint32_t n, uint32_t pads)
{
    brk_fx_process_ctx(brk_fx_default_context_ptr, in, thru, echo, verb, post, l, r, n, pads);
}
