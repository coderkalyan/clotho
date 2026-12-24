parameter int N = 2;
typedef int T;

interface class I;
  parameter int N = 1;
  typedef byte T;
endclass

class C implements I;
  function void show();
    $display("in C: %0d %0d", N, $bits(T));
    $display("in I: %0d %0d", I::N, $bits(I::T));
  endfunction
endclass

module top;
  C c;
  initial begin
    c = new;
    c.show();
  end
endmodule
