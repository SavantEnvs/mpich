/* File-input target for hydra's SLURM node-list parser (src/pm/hydra/lib/tools/bootstrap/
 * external/slurm_query_node_list.c), which mpiexec runs under SLURM to turn the job's
 * SLURM_NODELIST ("h[00-12,14],x3"), SLURM_NNODES and SLURM_TASKS_PER_NODE ("2(x3),1")
 * environment into its node list. The input file holds those three values, one per line;
 * each present line is set in the environment (under both of SLURM's names), then HYDT_bscd_slurm_query_node_list runs
 * and the node list it returns is walked. The parser keeps its result in a static list
 * that is never reset, so this is a file-input target (one process per input). */
#include "hydra.h"
#include "bsci.h"
#include "slurm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_INPUT (64 * 1024)

int main(int argc, char **argv)
{
    /* HYDT_bscd_slurm_query_node_list only goes on when both names of each variable are set
     * (as SLURM sets them), so each line sets both. */
    static const char *const vars[][2] = {
        { "SLURM_JOB_NODELIST", "SLURM_NODELIST" },
        { "SLURM_JOB_NUM_NODES", "SLURM_NNODES" },
        { "SLURM_TASKS_PER_NODE", "SLURM_TASKS_PER_NODE" },
    };
    if (argc < 2) {
        fprintf(stderr, "usage: %s <input>\n", argv[0]);
        return 2;
    }
    FILE *fp = fopen(argv[1], "rb");
    if (!fp) {
        perror(argv[1]);
        return 2;
    }
    static char in[MAX_INPUT + 1];
    size_t len = fread(in, 1, MAX_INPUT, fp);
    fclose(fp);
    in[len] = 0;

    char *p = in;
    for (int i = 0; i < 3 && p; i++) {
        char *nl = strchr(p, '\n');
        if (nl)
            *nl = 0;
        setenv(vars[i][0], p, 1);
        setenv(vars[i][1], p, 1);
        p = nl ? nl + 1 : NULL;
    }

    struct HYD_node *list = NULL;
    HYD_status status = HYDT_bscd_slurm_query_node_list(&list);
    int nodes = 0;
    long long cores = 0;
    for (struct HYD_node *n = list; n; n = n->next) {
        nodes++;
        cores += n->core_count;
        if (n->hostname)
            printf("%s:%d\n", n->hostname, n->core_count);
    }
    printf("status=%d nodes=%d cores=%lld\n", (int) status, nodes, cores);
    return 0;
}
