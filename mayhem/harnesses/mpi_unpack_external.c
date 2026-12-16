/* File-input target for MPICH's unpack path: MPI_Unpack_external ("external32",
 * src/mpi/datatype/typerep/src/typerep_dataloop_pack_external.c and the dataloop
 * segment code) and MPI_Unpack (src/mpi/datatype/datatype_impl.c), which turn a
 * buffer of packed bytes, typically received from another process, into typed
 * memory. The first byte of the input picks the shape of a derived datatype
 * (contiguous, vector, indexed, struct, hvector of a resized type), the next
 * three bytes its counts, and the rest is the packed buffer that is unpacked
 * into it. MPI_Init runs once per process (singleton), so this is a file-input
 * target. Errors are returned, not fatal (MPI_ERRORS_RETURN). */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_INPUT (1 << 20)

static MPI_Datatype make_type(unsigned char sel, unsigned char a, unsigned char b, unsigned char c)
{
    MPI_Datatype t = MPI_DATATYPE_NULL, tmp;
    int n = (a & 15) + 1, bl = (b & 7) + 1, stride = bl + (c & 7);
    switch (sel % 6) {
        case 0:
            MPI_Type_contiguous(n, MPI_INT, &t);
            break;
        case 1:
            MPI_Type_vector(n, bl, stride, MPI_DOUBLE, &t);
            break;
        case 2: {
            int lens[3] = { bl, 1, n };
            int disps[3] = { 0, bl + (c & 3), bl + 4 + n };
            MPI_Type_indexed(3, lens, disps, MPI_SHORT, &t);
            break;
        }
        case 3: {
            int lens[3] = { 1, bl, n };
            MPI_Aint disps[3] = { 0, 8, 8 + 8 * bl };
            MPI_Datatype types[3] = { MPI_INT, MPI_DOUBLE, MPI_CHAR };
            MPI_Type_create_struct(3, lens, disps, types, &t);
            break;
        }
        case 4:
            MPI_Type_create_resized(MPI_LONG_LONG, 0, 8 * (1 + (c & 3)), &tmp);
            MPI_Type_create_hvector(n, bl, 8 * stride, tmp, &t);
            MPI_Type_free(&tmp);
            break;
        default: {
            int lens[2] = { bl, n };
            int disps[2] = { stride, 0 };
            MPI_Type_indexed(2, lens, disps, MPI_FLOAT, &tmp);
            MPI_Type_contiguous((c & 3) + 1, tmp, &t);
            MPI_Type_free(&tmp);
            break;
        }
    }
    MPI_Type_commit(&t);
    return t;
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
    unsigned char *in = malloc(MAX_INPUT);
    size_t len = fread(in, 1, MAX_INPUT, fp);
    fclose(fp);

    MPI_Init(&argc, &argv);
    MPI_Comm_set_errhandler(MPI_COMM_WORLD, MPI_ERRORS_RETURN);
    MPI_Comm_set_errhandler(MPI_COMM_SELF, MPI_ERRORS_RETURN);

    if (len >= 4) {
        MPI_Datatype t = make_type(in[0], in[1], in[2], in[3]);
        int outcount = (in[1] >> 4) + 1;
        MPI_Aint lb, extent, tlb, textent;
        MPI_Type_get_extent(t, &lb, &extent);
        MPI_Type_get_true_extent(t, &tlb, &textent);
        /* The output buffer must hold outcount elements of the type (the caller's side of
         * the MPI_Unpack contract); size it from the type's own extents. */
        size_t span = (size_t) (extent * (outcount - 1) + tlb + textent) + 64;
        char *out = calloc(1, span);
        char *base = out - tlb;
        /* The packed bytes go in a buffer of their own, as a receive buffer would be. */
        MPI_Aint plen = (MPI_Aint) (len - 4);
        char *packed = malloc((size_t) plen + 1);
        memcpy(packed, in + 4, (size_t) plen);

        MPI_Aint pos = 0;
        int rc = MPI_Unpack_external("external32", packed, plen, &pos, base, outcount, t);
        printf("unpack_external rc=%d pos=%ld\n", rc, (long) pos);

        int ipos = 0;
        rc = MPI_Unpack(packed, (int) plen, &ipos, base, outcount, t, MPI_COMM_WORLD);
        printf("unpack rc=%d pos=%d\n", rc, ipos);

        free(packed);
        free(out);
        MPI_Type_free(&t);
    }
    free(in);
    MPI_Finalize();
    return 0;
}
