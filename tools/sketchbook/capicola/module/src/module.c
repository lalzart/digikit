#include <dk/core/module.h>

/* The renderer payload is installed by the service's attach callback. */
static int32_t init(dk_module_ctx *ctx)
{
    (void)ctx;
    return DK_OK;
}

const dk_module_def dk_module = {.init = init};
