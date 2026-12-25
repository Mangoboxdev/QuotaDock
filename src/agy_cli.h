#ifndef AGY_CLI_H
#define AGY_CLI_H

#include "json_min.h"
#include <windows.h>

/* Optional installed Antigravity CLI. Caller owns the returned JSON. */
JsonVal *agy_cli_usage(volatile LONG *cancel);

#endif
