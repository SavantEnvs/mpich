/* File-input target for the PMI client (libpmi: src/pmi/src/pmi_v1.c, pmi_v2.c,
 * pmi_util.c, pmi_wire.c), the code every MPI process uses to parse the replies of its
 * process manager. The input is the process manager's side of the conversation: it is
 * written into one end of a socketpair (whose write side is then shut down, so a reply
 * that runs short reads EOF), PMI_FD names the other end, exactly as hydra hands a
 * PMI fd to the processes it launches, and the client runs its usual start-up sequence:
 * init (handshake + maxes), kvs name, universe size, appnum, a few KVS gets, a barrier,
 * finalize. The first byte picks PMI-1 (even) or PMI-2 (odd). PMI_Init keeps its state in
 * process globals, so this is a file-input target (one process per input). */
#include "pmi.h"
#include "pmi2.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* Kept below the default socket buffer, so writing the whole reply never blocks. */
#define MAX_INPUT (64 * 1024)

static void run_v1(void)
{
    int spawned = 0, size = 0, rank = 0, usize = 0, appnum = 0, rc;
    char name[1024] = "", val[1024] = "";
    rc = PMI_Init(&spawned);
    printf("PMI_Init rc=%d\n", rc);
    if (rc)
        return;
    PMI_Get_size(&size);
    PMI_Get_rank(&rank);
    PMI_Get_universe_size(&usize);
    PMI_Get_appnum(&appnum);
    rc = PMI_KVS_Get_my_name(name, sizeof(name));
    PMI_KVS_Put(name[0] ? name : "kvs", "key", "value");
    PMI_KVS_Commit(name[0] ? name : "kvs");
    PMI_Barrier();
    PMI_KVS_Get(name[0] ? name : "kvs", "PMI_process_mapping", val, sizeof(val));
    PMI_KVS_Get(name[0] ? name : "kvs", "key", val, sizeof(val));
    printf("size=%d rank=%d usize=%d appnum=%d name=%s\n", size, rank, usize, appnum, name);
    PMI_Finalize();
}

static void run_v2(void)
{
    int spawned = 0, size = 0, rank = 0, appnum = 0, rc, vallen = 0, found = 0;
    char name[1024] = "", val[1024] = "";
    rc = PMI2_Init(&spawned, &size, &rank, &appnum);
    printf("PMI2_Init rc=%d\n", rc);
    if (rc)
        return;
    PMI2_Job_GetId(name, sizeof(name));
    PMI2_Info_GetJobAttr("PMI_process_mapping", val, sizeof(val), &found);
    PMI2_KVS_Put("key", "value");
    PMI2_KVS_Fence();
    PMI2_KVS_Get(name, PMI2_ID_NULL, "key", val, sizeof(val), &vallen);
    PMI2_Info_GetNodeAttr("node", val, sizeof(val), &found, 0);
    printf("size=%d rank=%d appnum=%d name=%s\n", size, rank, appnum, name);
    PMI2_Finalize();
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <input>\n", argv[0]);
        return 2;
    }
    FILE *fp = fopen(argv[1], "rb");
    if (!fp) {
        perror(argv[1]);
        return 2;
    }
    static char in[MAX_INPUT];
    size_t len = fread(in, 1, sizeof(in), fp);
    fclose(fp);
    if (len < 1)
        return 0;

    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv))
        return 2;
    signal(SIGPIPE, SIG_IGN);
    size_t off = 1;
    while (off < len) {
        ssize_t n = write(sv[1], in + off, len - off);
        if (n <= 0)
            return 2;
        off += (size_t) n;
    }
    shutdown(sv[1], SHUT_WR);

    char fd[16];
    snprintf(fd, sizeof(fd), "%d", sv[0]);
    setenv("PMI_FD", fd, 1);
    setenv("PMI_RANK", "0", 1);
    setenv("PMI_SIZE", "2", 1);
    unsetenv("PMI_PORT");
    unsetenv("PMI_ID");

    if (in[0] & 1)
        run_v2();
    else
        run_v1();
    return 0;
}
