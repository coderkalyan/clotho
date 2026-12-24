// 8.24, 6.22.1: the out-of-block declaration matches the prototype in meaning; a matching
// type or an explicit default direction may be written differently.
typedef int T;

class C;
  extern function int by_vector(int a);
  extern function int by_typedef(int a);
  extern function int by_direction(int a);
endclass

function int C::by_vector(bit signed [31:0] a);
  return a + 1;
endfunction

function int C::by_typedef(T a);
  return a + 2;
endfunction

function int C::by_direction(input int a);
  return a + 3;
endfunction

module t;
  C c = new;
  initial begin
    $display("vector %0d", c.by_vector(10));
    $display("typedef %0d", c.by_typedef(10));
    $display("direction %0d", c.by_direction(10));
  end
endmodule
