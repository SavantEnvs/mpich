/* Known-answer probe for mayhem/test.sh, built with the project's normal
 * flags against the clean libmpl. Prints computed values that test.sh
 * compares with expected strings. */
#include "mpl.h"
#include <stdio.h>
#include <stdlib.h>

static void rankmap(const char *s, int sz)
{
    int map[64];
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", s);
    if (MPL_rankmap_str_to_array(buf, sz, map) != MPL_SUCCESS) {
        printf("rankmap %s: fail\n", s);
        return;
    }
    printf("rankmap %s:", s);
    for (int i = 0; i < sz; i++)
        printf(" %d", map[i]);
    char *out = NULL;
    MPL_rankmap_array_to_str(map, sz, &out);
    printf(" -> %s\n", out ? out : "(null)");
    MPL_free(out);
}

int main(void)
{
    rankmap("(vector,(0,2,2))", 4);
    rankmap("(vector,(0,1,3),(1,1,1))", 4);
    rankmap("(vector,[0,1]x2)", 4);
    rankmap("(vector,0,1,1,0)", 4);
    rankmap("garbage", 4);

    char val[64];
    const char *card = "description#node7$port#1234$ifname#10.0.0.1$";
    if (MPL_str_get_string_arg(card, "ifname", val, sizeof(val)) == MPL_SUCCESS)
        printf("ifname=%s\n", val);
    int port = -1;
    if (MPL_str_get_int_arg(card, "port", &port) == MPL_SUCCESS)
        printf("port=%d\n", port);
    printf("missing=%d\n", MPL_str_get_string_arg(card, "tag", val, sizeof(val)) == MPL_SUCCESS);

    char enc[128], *p = enc;
    int left = sizeof(enc);
    MPL_str_add_binary_arg(&p, &left, "bin", "\x01\xab\xff", 3);
    printf("encoded=%s\n", enc);
    char dec[8];
    int n = 0;
    MPL_str_get_binary_arg(enc, "bin", dec, sizeof(dec), &n);
    printf("decoded=%d:%02x%02x%02x\n", n, (unsigned char) dec[0], (unsigned char) dec[1],
           (unsigned char) dec[2]);
    return 0;
}
