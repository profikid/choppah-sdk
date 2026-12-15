/* SPDX-License-Identifier: MPL-2.0 */
/* What chpk_read() finds in every test pack, against the .txt beside it. "--say FILE": prints one instead. */
#include "dump.h"
#include <stdlib.h>
#include <string.h>

static uint8_t *load(const char *path, uint32_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b;
    long n;
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    rewind(f);
    b = (uint8_t *)malloc((size_t)n + 1u);
    *len = (uint32_t)fread(b, 1, (size_t)n, f);
    b[*len] = 0;
    fclose(f);
    return b;
}

int main(int argc, char **argv)
{
    int i, bad = 0, n = 0;
    if (argc == 3 && !strcmp(argv[1], "--say")) {
        uint32_t len;
        uint8_t *b = load(argv[2], &len);
        if (!b)
            return 2;
        chpk_dump(stdout, b, len);
        free(b);
        return 0;
    }
    for (i = 1; i < argc; i++) {
        char want_path[1024];
        uint32_t len, want_len, got_len;
        uint8_t *b = load(argv[i], &len), *exact, *want, *got;
        FILE *f = tmpfile();
        snprintf(want_path, sizeof want_path, "%s.txt", argv[i]);
        want = load(want_path, &want_len);
        if (!b || !want || !f) {
            printf("%s: no file, or no .txt beside it\n", argv[i]);
            return 2;
        }
        exact = (uint8_t *)malloc(len ? len : 1u);   /* (exactly as long as the file: a memory checker sees a step past it) */
        memcpy(exact, b, len);
        chpk_dump(f, exact, len);
        got_len = (uint32_t)ftell(f);
        rewind(f);
        got = (uint8_t *)malloc(got_len + 1u);
        got_len = (uint32_t)fread(got, 1, got_len, f);
        got[got_len] = 0;
        fclose(f);
        n++;
        if (got_len != want_len || memcmp(got, want, got_len)) {
            printf("%s differs. Found:\n%s\nexpected:\n%s\n", argv[i], (char *)got, (char *)want);
            bad++;
        }
        free(b); free(exact); free(want); free(got);
    }
    printf("%d packs, %d wrong\n", n, bad);
    return bad || !n;
}
