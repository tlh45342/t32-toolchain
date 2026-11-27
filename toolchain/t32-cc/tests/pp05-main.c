#define ADD(a,b) \
 ((a) + \
 (b))
#define VALUE 42
/* a comment that starts here
and ends here */
int main(void) {
    return ADD(20, 22); // VALUE should not be expanded here
}
