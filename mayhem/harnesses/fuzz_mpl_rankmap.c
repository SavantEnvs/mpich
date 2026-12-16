/* libFuzzer target for the PMI_process_mapping parser, MPL_rankmap_str_to_array
 * (src/mpl/src/mpl_rankmap.c). The mapping string comes from the process
 * manager (PMI) or the mpiexec -rankmap option. The first input byte picks the
 * number of ranks (the caller's world size, 1..256); the rest is the mapping
 * string, NUL-terminated in an exact-size copy. A parsed map is serialized back
 * with MPL_rankmap_array_to_str, as mpiexec does. */
#include "mpl.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static volatile size_t sink;

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1)
        return -1;
    int sz = (int) data[0] + 1;
    char *str = malloc(size);   /* size-1 bytes of string + NUL */
    if (!str)
        return 0;
    memcpy(str, data + 1, size - 1);
    str[size - 1] = '\0';
    /* exact size, so that the sanitizer catches any overrun */
    int *map = malloc(sizeof(int) * sz);
    if (!map) {
        free(str);
        return 0;
    }
    for (int i = 0; i < sz; i++)
        map[i] = -1;
    if (MPL_rankmap_str_to_array(str, sz, map) == MPL_SUCCESS) {
        char *out = NULL;
        if (MPL_rankmap_array_to_str(map, sz, &out) == MPL_SUCCESS && out) {
            sink = strlen(out);
            MPL_free(out);
        }
    }
    free(map);
    free(str);
    return 0;
}
