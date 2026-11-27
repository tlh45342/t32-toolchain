union word { int i; char c; };
int main(void) { union word w; w.i = 7; return w.i; }
