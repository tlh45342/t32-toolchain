union Word { int value; char bytes[4]; };
int main(void) { union Word w; w.value = 17; return w.value; }
