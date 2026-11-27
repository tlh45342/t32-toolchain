#define ID(x) x
#define FN(x) ((x)+1)
int main(void) { return ID(FN)(41); }
