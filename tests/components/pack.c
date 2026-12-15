/* SPDX-License-Identifier: MPL-2.0 */
/* The pack reader by itself, without the engine. */
#include <choppah/pack/pack.h>

int main(void)
{
    static chpk_t pack;
    static const unsigned char no_pack[20] = "not a pack at all";
    return chpk_read(&pack, no_pack, sizeof no_pack) == CHPK_E_KIND ? 0 : 1;
}
