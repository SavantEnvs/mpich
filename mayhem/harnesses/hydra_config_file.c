/* File-input target for mpiexec's configuration file (HYDRA_CONFIG_FILE, ~/.mpiexec.hydra.conf,
 * -configfile): src/pm/hydra/mpiexec/get_parameters.c reads it with HYDU_parse_hostfile and
 * process_config_token, then feeds the tokens through the mpiexec option table
 * (mpiexec/options.c, HYDU_parse_array) and post-processing, exactly as mpiexec does before
 * it launches anything. This program points HYDRA_CONFIG_FILE at the input and runs the same
 * start-up steps as mpiexec's main (debug init, process-group init, then
 * HYD_uii_mpx_get_parameters) and prints the executables it parsed. Nothing is launched: the
 * program stops after parsing. mpiexec's own main (mpiexec.c) is compiled in under another
 * name, for the globals it defines. Option handlers may exit (e.g. -h), and state is global,
 * so this is a file-input target (one process per input). */
#include "hydra_server.h"
#include "hydra.h"
#include "mpiexec.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <config file>\n", argv[0]);
        return 2;
    }
    setenv("HYDRA_CONFIG_FILE", argv[1], 1);

    HYD_status status = HYDU_dbg_init("mpiexec");
    if (status != HYD_SUCCESS)
        return 2;
    PMISERV_pg_init();

    char *args[] = { (char *) "/usr/bin/mpiexec.hydra", NULL };
    status = HYD_uii_mpx_get_parameters(args);
    printf("status=%d\n", (int) status);
    for (struct HYD_exec *e = HYD_uii_mpx_exec_list; e; e = e->next)
        printf("exec %s procs=%d\n", e->exec_len && e->exec[0] ? e->exec[0] : "(none)", e->proc_count);
    return 0;
}
