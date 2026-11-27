#define A(x) B(x)
#define B(x) A(x)
int main(void) { return A(42); }
