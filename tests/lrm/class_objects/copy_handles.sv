// 8.12: a shallow copy copies handles, not objects, also handles in arrays and
// a handle to the object being copied.
class A;
  int j = 5;
endclass

class B;
  int i = 1;
  A a = new;
  A list[$];
  B self;
endclass

module top;
  B b1, b2;
  initial begin
    b1 = new;
    b1.list.push_back(b1.a);
    b1.self = b1;
    b2 = new b1;
    b2.i = 10;
    b2.a.j = 50;
    $display("i %0d %0d", b1.i, b2.i);
    $display("a.j %0d %0d", b1.a.j, b2.a.j);
    $display("array element shared %0d", b2.list[0] == b1.a);
    $display("self is the original %0d %0d", b2.self == b1, b2.self == b2);
    b2.a = new;
    $display("replaced %0d %0d", b1.a.j, b2.a.j);
  end
endmodule
