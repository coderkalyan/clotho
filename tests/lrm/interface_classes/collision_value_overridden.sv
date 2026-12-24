interface class A;
  parameter int N = 3;
endclass

interface class B;
  parameter int N = 4;
endclass

interface class J extends A, B;
  parameter int N = A::N * 10 + B::N;
endclass

module top;
  initial $display("%0d %0d %0d", A::N, B::N, J::N);
endmodule
