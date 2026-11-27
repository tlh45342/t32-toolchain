#include "pp02-config.h"
#include "pp02-config.h"
#if defined(PP02_ANSWER) && PP02_ANSWER >= 256
#if 0
#include "this-must-not-exist.h"
#define PP02_BAD 1
#else
#define PP02_SELECTED PP02_ANSWER
#endif
#elif 1
#define PP02_SELECTED 7
#else
#define PP02_SELECTED 9
#endif
#ifdef PP02_BAD
#error inactive branch leaked a macro
#endif
int main(void) { return PP02_SELECTED; }
