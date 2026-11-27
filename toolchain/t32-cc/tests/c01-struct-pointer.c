struct Point { int x; int y; };
int read_x(struct Point *p) { return p->x; }
int main(void) { struct Point p; p.x = 9; return read_x(&p); }
