#define FN(x) ((x)+1)
#define ID(x) x
#define WRAP(x) ID(x)
int main(void) { return WRAP(ID(FN))(41); }
