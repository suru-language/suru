#include "suru/backend.h"

#include <stddef.h>

#include <llvm-c/Core.h>
#include <llvm/Config/llvm-config.h>

SuruBackendInfo suru_backend_info(void)
{
    return (SuruBackendInfo){
        .name = "LLVM",
        .version = LLVM_VERSION_STRING,
    };
}

bool suru_backend_probe(void)
{
    LLVMContextRef context = LLVMContextCreate();

    if (context == NULL) {
        return false;
    }

    LLVMContextDispose(context);
    return true;
}
