#define ADD(x,y) ((x)+(y))
#define DOUBLE(x) ADD(x,x)
#define ID(x) x
int main(void) { return DOUBLE(ID(21)); }
