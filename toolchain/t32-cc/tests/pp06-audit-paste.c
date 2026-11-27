#define JOIN(a,b) a##b
#define X 7
#define Y 2
#define XY 42
int main(void) { return JOIN(X,Y); }
