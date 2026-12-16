/* File-input target for the collective-selection tuning JSON
 * (src/mpi/coll/src/csel_json.c, csel_load.c, csel_validation.c,
 * csel_search.c). MPICH reads the file named by the CVAR
 * MPIR_CVAR_COLL_SELECTION_JSON_FILE during MPI_Init, so this program points
 * that CVAR at argv[1] and runs a singleton MPI job that calls a few
 * collectives (each one searches the loaded selection tree).
 * MPI_Init runs once per process, so this is a file-input target, not a
 * libFuzzer loop. A rejected file ends in MPICH's own abort (exit 15). */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <selection.json>\n", argv[0]);
        return 2;
    }
    setenv("MPIR_CVAR_COLL_SELECTION_JSON_FILE", argv[1], 1);
    MPI_Init(&argc, &argv);

    int in = 21, out = 0;
    MPI_Allreduce(&in, &out, 1, MPI_INT, MPI_SUM, MPI_COMM_WORLD);
    int buf[4] = { out, 1, 2, 3 };
    MPI_Bcast(buf, 4, MPI_INT, 0, MPI_COMM_WORLD);
    MPI_Reduce(&in, &out, 1, MPI_INT, MPI_MAX, 0, MPI_COMM_WORLD);
    MPI_Allgather(&in, 1, MPI_INT, buf, 1, MPI_INT, MPI_COMM_WORLD);
    MPI_Barrier(MPI_COMM_WORLD);
    printf("allreduce=%d bcast=%d\n", out, buf[0]);

    MPI_Finalize();
    return 0;
}
