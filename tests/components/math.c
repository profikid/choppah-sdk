#include "choppah/engine/brk_math.h"

int main(void)
{
    const float actual = brk_exp2f_c(1.0f);
    return actual > 1.999f && actual < 2.001f ? 0 : 1;
}
