// 6.18: a typedef, a type parameter assignment and the type operator can select a type
// from a class that is still incomplete, also through a nested class; any declaration
// can once the class is complete.
module t;
  typedef C;
  typedef C::T a_t;
  localparam type b_t = C::T;
  var type(C::T) c;
  typedef C::Inner::T e_t;
  a_t a;
  b_t b;
  e_t e;

  class C;
    typedef shortint T;
    class Inner;
      typedef byte T;
    endclass
  endclass

  C::T d;
  initial begin
    $display("typedef %0d", $bits(a));
    $display("parameter %0d", $bits(b));
    $display("type operator %0d", $bits(c));
    $display("nested class %0d", $bits(e));
    $display("complete %0d", $bits(d));
  end
endmodule
