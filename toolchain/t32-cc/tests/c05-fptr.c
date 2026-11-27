int f(void) { return 3; }
int main(void) { int (*p)(void) = f; return p(); }
