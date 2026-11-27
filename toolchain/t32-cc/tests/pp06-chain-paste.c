#define CAT(a,b) a##b
#define EVAL(x) x
#define FN(x) ((x)+1)
#define TARGET FN
int main(void) { return EVAL(CAT(TAR,GET))(41); }
