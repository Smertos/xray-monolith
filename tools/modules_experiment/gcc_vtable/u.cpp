import m;
struct C : A { int f() override {return 5;} };
int main(){ P p; p.a=new C; A x; return p.a->f()+x.f(); }
