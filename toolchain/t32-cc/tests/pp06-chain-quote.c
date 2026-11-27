#define FN(x) ((x)+1)
#define ID(x) x
const char *s = "ID(FN)(41)";
int main(void) { return ID(FN)(41); }
