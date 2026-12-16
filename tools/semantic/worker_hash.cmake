cmake_minimum_required(VERSION 3.21)
file(SHA256 "${WORKER}" digest)
file(SIZE "${WORKER}" length)
file(MAKE_DIRECTORY "${DEST}")
file(CONFIGURE OUTPUT "${DEST}/worker_hash.h" CONTENT
"#define DSVM_WORKER_HASH \"@digest@\"
#define DSVM_WORKER_BYTES @length@ull
" @ONLY NEWLINE_STYLE LF)
