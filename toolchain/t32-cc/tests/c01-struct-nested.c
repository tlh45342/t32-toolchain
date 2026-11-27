struct Inner { int x; };
struct Outer { struct Inner inner; int y; };
int main(void) { struct Outer o; o.inner.x = 3; return o.inner.x; }
