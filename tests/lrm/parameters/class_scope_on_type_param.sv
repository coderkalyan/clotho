// 6.20.3: C::T with C a type parameter is allowed in a type parameter, a typedef and type().
package p;
  class X;
    typedef byte T;
  endclass
  class Y;
    typedef int T;
  endclass
endpackage
module m #(type C = p::X);
  localparam type A_t = C::T;
  typedef C::T B_t;
  A_t a;
  B_t b;
  var type(C::T) c;
  task show();
    $display("%0d %0d %0d", $bits(a), $bits(b), $bits(c));
  endtask
endmodule
module top;
  m u0();
  m #(p::Y) u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
