// The soft constraints of a derived class have a higher priority than those of its base classes
// (18.5.13.1).
module t;
  class A;
    rand bit [3:0] x;
    constraint a { soft x == 1; }
  endclass

  class B extends A;
    constraint b { soft x == 2; }
  endclass

  class D extends B;
    constraint d { soft x == 3; }
  endclass

  A a;
  B b;
  D d;
  int ret;

  initial begin
    b = new;
    a = b;
    ret = a.randomize();
    $display("B: returned %0d x=%0d", ret, a.x);
    d = new;
    a = d;
    ret = a.randomize();
    $display("D: returned %0d x=%0d", ret, a.x);
  end
endmodule
