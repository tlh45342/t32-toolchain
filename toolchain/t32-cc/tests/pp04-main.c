#include <pp04-values.h>
#if defined(PP04_SWITCH) && PP04_SWITCH == 2
int main(void) { return PP04_FROM_HEADER + PP04_SWITCH; }
#else
int main(void) { return 0; }
#endif
