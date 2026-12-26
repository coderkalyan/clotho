// 18.9, 18.5.10: a static block named through a package handle is the object's.
package p;
  class A; rand bit [7:0] x; static constraint c { x == 1; } endclass
  class B extends A; static constraint c { x == 2; } endclass
  A h;
endpackage
module t;
  p::B b; p::A h2;
  initial begin b = new; p::h = b; h2 = b;
    p::h.c.constraint_mode(0);
    $display("pkg handle: %0d, local handle %0d", p::h.c.constraint_mode(), h2.c.constraint_mode());
    $display("ran %0d", b.randomize());
  end
endmodule
