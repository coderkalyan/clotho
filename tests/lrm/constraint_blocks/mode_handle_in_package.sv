// 18.9: a handle named through a package acts on the block that the object has.
package p;
  class A; rand bit [7:0] x; constraint c { x == 1; } endclass
  class B extends A; constraint c { x == 2; } endclass
  A h;
endpackage
module t;
  p::B b;
  initial begin b = new; p::h = b;
    p::h.c.constraint_mode(0);
    $display("mode %0d", p::h.c.constraint_mode());
  end
endmodule
