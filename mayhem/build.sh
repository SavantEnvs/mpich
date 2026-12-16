#!/usr/bin/env bash
# mayhem/build.sh — build MPICH's fuzz targets and the KAT probe used by mayhem/test.sh.
#
#  1. autogen.sh (needs modules/mydef_boot, cached in the image under /opt/toolchains/deps).
#  2. PMI + MPL stand-alone (src/pmi/configure), sanitized + SanCov, as upstream's
#     .clusterfuzzlite/build.sh does: fuzz_pmi_wire, fuzz_mpl_argstr (upstream harnesses in
#     test/fuzz) and fuzz_mpl_rankmap (ours).
#  3. Full MPICH (ch3:sock, static, with ROMIO), sanitized: libmpi for csel_json_init (the
#     collective selection JSON read by MPI_Init) and libhydra for fuzz_hydra_hostfile (mpiexec -f).
#     File-input programs: mpi_unpack_external (MPI_Unpack_external/MPI_Unpack), romio_hints
#     (the ROMIO_HINTS file read by MPI_File_open), pmi_client
#     (PMI-1/PMI-2 client replies over PMI_FD), hydra_slurm_env (SLURM node-list env) and
#     hydra_config_file (mpiexec's config file + option parsing).
#  4. PMI + MPL again with the project's normal flags, for the KAT probe (test oracle).
# All build trees live under mayhem/build (gitignored by mayhem/.gitignore); binaries go to
# mayhem/bin. Re-runnable and offline.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
B="$SRC/mayhem/build"
BIN="$SRC/mayhem/bin"
mkdir -p "$B" "$BIN"

# --- 1. autogen -------------------------------------------------------------------------------
MYDEF=$(ls -d /opt/toolchains/deps/mydef_boot-*/src | head -n1)
if [ ! -e modules/mydef_boot/bin/mydef_page ]; then
    mkdir -p modules/mydef_boot
    cp -a "$MYDEF"/. modules/mydef_boot/
    chmod -R u+w modules/mydef_boot
fi
if [ ! -x configure ] || [ ! -x src/mpi/romio/configure ]; then
    # -quick skips hwloc/ofi/ucx/yaksa (submodules the checkout lacks) and ROMIO; -with-romio
    # puts ROMIO (in-tree) back. -quick leaves AUTORECONF empty, so set it.
    AUTORECONF=autoreconf ./autogen.sh -quick -with-romio
fi
# The stand-alone PMI build (as upstream's .clusterfuzzlite/build.sh) needs src/pmi/mpl.
[ -x src/pmi/mpl/configure ] || ./autogen.sh -do=pmi

# LeakSanitizer off at build time (also keeps configure's test programs from failing on leaks).
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$B/lsan_off.o"
LSAN_OFF="$B/lsan_off.o"
# As an archive pulled in with -u for the autotools builds: hydra repeats $LIBS on its link lines,
# and a repeated archive (unlike a repeated object) is not a duplicate definition.
rm -f "$B/liblsan_off.a"; ar rcs "$B/liblsan_off.a" "$LSAN_OFF"
LSAN_LIBS="-Wl,-u,__lsan_is_turned_off $B/liblsan_off.a -lstdc++"

FUZZ_CFLAGS="$SANITIZER_FLAGS -fsanitize=fuzzer-no-link $DEBUG_FLAGS -O1"

# --- 2. PMI + MPL, sanitized + SanCov -----------------------------------------------------------
mkdir -p "$B/pmi"
( cd "$B/pmi"
  [ -f Makefile ] || "$SRC/src/pmi/configure" --disable-shared --enable-silent-rules \
        CC="$CC" CFLAGS="$FUZZ_CFLAGS" LIBS="$LSAN_LIBS"
  make -j"$MAYHEM_JOBS" )

$CC $SANITIZER_FLAGS $DEBUG_FLAGS -x c -c "$STANDALONE_FUZZ_MAIN" -o "$B/standalone_main.o"

pmi_inc=(-I "$B/pmi/include" -I "$SRC/src/pmi/include" -I "$SRC/src/pmi/src"
         -I "$B/pmi/mpl/include" -I "$SRC/src/pmi/mpl/include")
# build_fuzzer <name> <source> <libs...>
build_fuzzer() {
    local name=$1 src=$2; shift 2
    $CC $FUZZ_CFLAGS "${pmi_inc[@]}" -c "$src" -o "$B/$name.o"
    $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$B/$name.o" "$@" "$LSAN_OFF" -lpthread -o "$BIN/$name"
    $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$B/standalone_main.o" "$B/$name.o" "$@" "$LSAN_OFF" -lpthread \
        -o "$BIN/$name-standalone"
}
build_fuzzer fuzz_pmi_wire "$SRC/test/fuzz/fuzz_pmi_wire.c" "$B/pmi/.libs/libpmiutil.a" "$B/pmi/mpl/.libs/libmpl.a"
build_fuzzer fuzz_mpl_argstr "$SRC/test/fuzz/fuzz_mpl_argstr.c" "$B/pmi/mpl/.libs/libmpl.a"
build_fuzzer fuzz_mpl_rankmap "$SRC/mayhem/harnesses/fuzz_mpl_rankmap.c" "$B/pmi/mpl/.libs/libmpl.a"

# --- 3. full MPICH, sanitized -------------------------------------------------------------------
mkdir -p "$B/mpich"
( cd "$B/mpich"
  [ -f Makefile ] || "$SRC/configure" --prefix="$B/install" --with-device=ch3:sock \
        --disable-fortran --disable-cxx --enable-romio --without-hwloc \
        --with-datatype-engine=dataloop --disable-shared --enable-fast=O1 --enable-silent-rules \
        --disable-doc CC="$CC" CFLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS" LDFLAGS="$SANITIZER_FLAGS" \
        LIBS="$LSAN_LIBS"
  make -j"$MAYHEM_JOBS"
  make install >/dev/null )
"$B/install/bin/mpicc" $SANITIZER_FLAGS $DEBUG_FLAGS "$SRC/mayhem/harnesses/csel_json_init.c" \
    "$LSAN_OFF" -o "$BIN/csel_json_init"
cp -f "$B/install/bin/mpiexec.hydra" "$B/install/bin/hydra_pmi_proxy" "$BIN/"

# hydra hostfile parser (mpiexec -f), in-process. hydra's utility sources that parse the file
# are recompiled with SanCov (the rest comes from the sanitized libhydra.a, whose copies of these
# members are then not pulled in).
H="$SRC/src/pm/hydra"; HB="$B/mpich/src/pm/hydra"
hydra_inc=(-DHAVE_CONFIG_H -I "$HB" -I "$H" -I "$HB/include" -I "$H/include" -I "$H/lib"
           -I "$H/lib/tools/topo" -I "$H/lib/tools/bootstrap/include" -I "$H/lib/tools/bootstrap/utils"
           -I "$H/lib/tools/demux" -I "$SRC/src/pmi/src" -I "$B/mpich/src/mpl/include" -I "$SRC/src/mpl/include")
hydra_objs=()
for u in args alloc others string; do
    $CC $FUZZ_CFLAGS "${hydra_inc[@]}" -c "$H/lib/utils/$u.c" -o "$B/hydra_$u.o"
    hydra_objs+=("$B/hydra_$u.o")
done
$CC $FUZZ_CFLAGS "${hydra_inc[@]}" -c "$SRC/mayhem/harnesses/fuzz_hydra_hostfile.c" -o "$B/fuzz_hydra_hostfile.o"
hydra_libs=("${hydra_objs[@]}" "$HB/.libs/libhydra.a" "$B/mpich/src/pmi/.libs/libpmiutil.a"
            "$B/mpich/src/mpl/.libs/libmpl.a")
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$B/fuzz_hydra_hostfile.o" "${hydra_libs[@]}" \
    "$LSAN_OFF" -lpthread -o "$BIN/fuzz_hydra_hostfile"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$B/standalone_main.o" "$B/fuzz_hydra_hostfile.o" "${hydra_libs[@]}" \
    "$LSAN_OFF" -lpthread -o "$BIN/fuzz_hydra_hostfile-standalone"

# File-input programs (one process per input: each keeps state in process globals or runs
# MPI_Init/PMI_Init once).
# MPI_Unpack_external / MPI_Unpack of packed bytes into a derived datatype (singleton MPI).
"$B/install/bin/mpicc" $SANITIZER_FLAGS $DEBUG_FLAGS "$SRC/mayhem/harnesses/mpi_unpack_external.c" \
    "$LSAN_OFF" -o "$BIN/mpi_unpack_external"
# ROMIO hints file (ROMIO_HINTS) read by MPI_File_open.
"$B/install/bin/mpicc" $SANITIZER_FLAGS $DEBUG_FLAGS "$SRC/mayhem/harnesses/romio_hints.c" \
    "$LSAN_OFF" -o "$BIN/romio_hints"
# PMI client reply parsing, against the SanCov libpmi from step 2.
$CC $FUZZ_CFLAGS "${pmi_inc[@]}" -c "$SRC/mayhem/harnesses/pmi_client.c" -o "$B/pmi_client.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$B/pmi_client.o" "$B/pmi/.libs/libpmi.a" "$B/pmi/.libs/libpmiutil.a" \
    "$B/pmi/mpl/.libs/libmpl.a" "$LSAN_OFF" -lpthread -o "$BIN/pmi_client"
# hydra's SLURM node-list parser (SLURM_NODELIST / SLURM_TASKS_PER_NODE), recompiled with SanCov.
$CC $FUZZ_CFLAGS "${hydra_inc[@]}" -I "$H/lib/tools/bootstrap/external" \
    -c "$H/lib/tools/bootstrap/external/slurm_query_node_list.c" -o "$B/hydra_slurm_query_node_list.o"
$CC $FUZZ_CFLAGS "${hydra_inc[@]}" -I "$H/lib/tools/bootstrap/external" \
    -c "$SRC/mayhem/harnesses/hydra_slurm_env.c" -o "$B/hydra_slurm_env.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$B/hydra_slurm_env.o" "$B/hydra_slurm_query_node_list.o" \
    "${hydra_libs[@]}" "$LSAN_OFF" -lpthread -o "$BIN/hydra_slurm_env"
# mpiexec's config file + option parsing: mpiexec's own sources recompiled with SanCov
# (mpiexec.c's main renamed, the harness provides main).
mpx_objs=()
for u in mpiexec options get_parameters uiu pg debugger pmiserv_kvs pmiserv_publish pmiserv_spawn \
         pmiserv_misc pmiserv_cb pmiserv_pmi pmiserv_pmci pmiserv_utils; do
    extra=(); [ "$u" = mpiexec ] && extra=(-Dmain=hydra_mpiexec_main)
    $CC $FUZZ_CFLAGS "${hydra_inc[@]}" -I "$H/mpiexec" -DHYDRA_CONF_FILE=\"$B/install/etc/mpiexec.hydra.conf\" \
        "${extra[@]}" -c "$H/mpiexec/$u.c" -o "$B/mpx_$u.o"
    mpx_objs+=("$B/mpx_$u.o")
done
$CC $FUZZ_CFLAGS "${hydra_inc[@]}" -I "$H/mpiexec" -c "$SRC/mayhem/harnesses/hydra_config_file.c" \
    -o "$B/hydra_config_file.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$B/hydra_config_file.o" "${mpx_objs[@]}" "${hydra_libs[@]}" \
    "$LSAN_OFF" -lpthread -o "$BIN/hydra_config_file"

# --- 4. PMI + MPL with normal flags, for the KAT probe --------------------------------------------
mkdir -p "$B/pmi-clean"
( cd "$B/pmi-clean"
  [ -f Makefile ] || env -u CFLAGS -u LDFLAGS "$SRC/src/pmi/configure" --disable-shared \
        --enable-silent-rules CC="$CC" CFLAGS="-O2 $COVERAGE_FLAGS" LDFLAGS="$COVERAGE_FLAGS"
  make -j"$MAYHEM_JOBS" )
$CC -O2 $COVERAGE_FLAGS -I "$B/pmi-clean/mpl/include" -I "$SRC/src/pmi/mpl/include" \
    "$SRC/mayhem/harnesses/kat_mpl.c" "$B/pmi-clean/mpl/.libs/libmpl.a" -lpthread -o "$BIN/kat_mpl"

ls -l "$BIN"
