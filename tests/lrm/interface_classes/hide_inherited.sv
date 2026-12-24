interface class I;
  parameter int N = 1;
  typedef byte T;
endclass

interface class J extends I;
  parameter int N = 2;
  typedef int T;
endclass

interface class K extends J;
endclass

module top;
  initial begin
    $display("I: %0d %0d", I::N, $bits(I::T));
    $display("J: %0d %0d", J::N, $bits(J::T));
    $display("K: %0d %0d", K::N, $bits(K::T));
  end
endmodule
