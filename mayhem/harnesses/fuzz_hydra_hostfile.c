/* libFuzzer target for hydra's hostfile parser, the code behind `mpiexec -f <hostfile>`
 * (and the PBS/Cobalt/LoadLeveler node files): HYDU_parse_hostfile reads the file line by
 * line, splits it with HYDU_str_to_strlist and hands every token to
 * HYDU_process_mfile_token, which builds the node list ("host:count", "binding=...",
 * "user=..."). The input is written to a scratch file under $TMPDIR (default /tmp), parsed exactly as
 * mpiexec's -f option does (mpiexec/options.c mfile_fn), and the resulting node list is
 * walked and freed. */
#include "hydra.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static char path[4096];
static volatile size_t sink;

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (!path[0]) {
        const char *tmp = getenv("TMPDIR");
        snprintf(path, sizeof(path), "%s/hydra-hostfile-%d", tmp && *tmp ? tmp : "/tmp", (int) getpid());
    }
    FILE *fp = fopen(path, "wb");
    if (!fp)
        return 0;
    if (size && fwrite(data, 1, size, fp) != size) {
        fclose(fp);
        return 0;
    }
    fclose(fp);

    struct HYD_node *node_list = NULL;
    HYD_status status = HYDU_parse_hostfile(path, &node_list, HYDU_process_mfile_token);
    if (status == HYD_SUCCESS) {
        for (struct HYD_node *n = node_list; n; n = n->next) {
            sink += n->core_count + strlen(n->hostname);
            if (n->user)
                sink += strlen(n->user);
            if (n->local_binding)
                sink += strlen(n->local_binding);
        }
    }
    if (node_list)
        HYDU_free_node_list(node_list);
    unlink(path);
    return 0;
}
