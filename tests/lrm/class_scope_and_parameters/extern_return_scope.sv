// 8.24: a return type defined in the class is named with the class scope; an
// argument type of the class needs none.
typedef real T;

class C;
  typedef byte T;
  extern function T f();
  extern function real f2();
  extern function int width(T x);
endclass

function C::T C::f();
  return 8'hFF;
endfunction

function real C::f2();
  return 2.5;
endfunction

function int C::width(T x);
  return $bits(x);
endfunction

module t;
  C c = new;
  initial begin
    $display("class type %0d", c.f());
    $display("outer type %0.1f", c.f2());
    $display("argument %0d", c.width(1));
  end
endmodule
