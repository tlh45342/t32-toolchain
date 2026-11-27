#define FN(x) ((x)+1)
#define ID(x) x
#define CALL(f,x) f(x)
int main(void) { return CALL(ID(FN),41); }
