#define FN(x) ((x)+1)
#define ALIAS FN
int main(void) { return ALIAS(41); }
