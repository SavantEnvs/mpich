/* File-input target for ROMIO's hints file (src/mpi/romio/adio/common/system_hints.c):
 * every MPI_File_open reads the file named by ROMIO_HINTS ("key value" per line), merges it
 * into the file's info, and ADIO then parses the hint values, among them cb_config_list
 * (cb_config_list.c, ADIOI_cb_config_list_parse), cb_buffer_size, cb_nodes, striping and
 * the romio_* switches. This program points ROMIO_HINTS at the input, opens a scratch
 * file under $TMPDIR with MPI_File_open (singleton MPI), writes and reads a few bytes
 * through the hinted file handle, prints the resulting info and closes it. MPI_Init runs
 * once per process, so this is a file-input target. */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <hints file>\n", argv[0]);
        return 2;
    }
    setenv("ROMIO_HINTS", argv[1], 1);

    const char *tmp = getenv("TMPDIR");
    char path[4096];
    snprintf(path, sizeof(path), "%s/romio-hints-XXXXXX", tmp && *tmp ? tmp : "/tmp");
    int fd = mkstemp(path);
    if (fd < 0) {
        perror("mkstemp");
        return 2;
    }
    close(fd);

    MPI_Init(&argc, &argv);
    MPI_File fh;
    int rc = MPI_File_open(MPI_COMM_WORLD, path, MPI_MODE_RDWR, MPI_INFO_NULL, &fh);
    printf("open rc=%d\n", rc);
    if (rc == MPI_SUCCESS) {
        int data[16], back[16];
        for (int i = 0; i < 16; i++)
            data[i] = i * 3;
        MPI_File_write_at_all(fh, 0, data, 16, MPI_INT, MPI_STATUS_IGNORE);
        MPI_File_read_at_all(fh, 0, back, 16, MPI_INT, MPI_STATUS_IGNORE);
        MPI_Info info;
        if (MPI_File_get_info(fh, &info) == MPI_SUCCESS) {
            int nkeys = 0;
            MPI_Info_get_nkeys(info, &nkeys);
            for (int i = 0; i < nkeys; i++) {
                char key[MPI_MAX_INFO_KEY + 1], val[MPI_MAX_INFO_VAL + 1];
                int flag = 0;
                MPI_Info_get_nthkey(info, i, key);
                MPI_Info_get(info, key, MPI_MAX_INFO_VAL, val, &flag);
                if (flag)
                    printf("%s=%s\n", key, val);
            }
            MPI_Info_free(&info);
        }
        MPI_File_close(&fh);
    }
    MPI_Finalize();
    unlink(path);
    return 0;
}
