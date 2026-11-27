#define BASE 20
#if (BASE * 2 + 2 == 42) && !defined(MISSING)
#define RESULT 42
#elif 1
#define RESULT 0
#else
#define RESULT 1
#endif
int main(void) { return RESULT; }
