#define SUM(a,b) ((a)+(b))
#define TWICE(x) SUM(x,x)
#define ID(x) x
#define JOIN(a,b) a##b
#define TEXT(x) #x
#define EMPTY() 42
#define ANSWER 21
int main(void) { return TWICE(ANSWER); }
