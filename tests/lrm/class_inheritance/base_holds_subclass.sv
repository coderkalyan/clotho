// 8.13, 8.27: a base class may have a property of the type of its own subclass; the
// properties of both classes stay distinct.
module t;
  typedef class Derived;

  class Base;
    int a = 3;
    Derived child;
    int b = 30;
  endclass

  class Derived extends Base;
    int c = 37;
    int d = 7;
  endclass

  initial begin
    Derived p;
    Derived q;
    p = new;
    q = new;
    $display("initial %0d %0d %0d %0d", p.a, p.b, p.c, p.d);
    p.child = q;
    p.child.a = 4;
    p.child.b = 40;
    p.child.c = 47;
    p.child.d = 8;
    $display("child %0d %0d %0d %0d", q.a, q.b, q.c, q.d);
    $display("parent %0d %0d %0d %0d", p.a, p.b, p.c, p.d);
    $display("handles %0d %0d", p.child == q, q.child == null);
  end
endmodule
