#define FN(x) ((x)+1)
#define A FN
#define B A
#define C B
int main(void) { return C(41); }
