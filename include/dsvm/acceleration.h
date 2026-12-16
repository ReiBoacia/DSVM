#ifndef DSVM_ACCELERATION_H
#define DSVM_ACCELERATION_H
#include <stdint.h>

/* Zero-initialized options prefer a verified GPU. Explicit CUDA is a
   diagnostic request: never disguise a failed accelerator as success. */
typedef enum { SEM_AUTO=0, SEM_CPU=1, SEM_CUDA=2 } SemAccelerator;
enum { SEM_DEVICE_NONE=0, SEM_DEVICE_X64=1, SEM_DEVICE_AVX2=2, SEM_DEVICE_CUDA=3 };
typedef enum {
    SEM_GPU_OK=0, SEM_GPU_NO_DRIVER, SEM_GPU_DRIVER_VERSION, SEM_GPU_NO_DEVICE,
    SEM_GPU_ARCH, SEM_GPU_MEMORY, SEM_GPU_NO_LIBRARY, SEM_GPU_INTEGRITY,
    SEM_GPU_LOAD, SEM_GPU_REGISTER, SEM_GPU_PLACEMENT, SEM_GPU_CONTEXT,
    SEM_GPU_CRASH, SEM_GPU_TIMEOUT, SEM_GPU_INFERENCE, SEM_GPU_COUNT
} SemGpuIssue;
#define DSVM_GPU_MIN_FREE_MIB 2304u
#define DSVM_GPU_MIN_CC 75u
#define DSVM_GPU_MIN_DRIVER_API 13000u
typedef struct {
    uint32_t reason, error, driver, cc, free_mib, total_mib, layers, total_layers, adapter;
    char device[96];
} SemDeviceInfo;
#endif
