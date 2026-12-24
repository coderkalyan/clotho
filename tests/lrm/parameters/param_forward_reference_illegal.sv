// 6.5, 6.20.1: a parameter can depend on earlier parameters only, since data are declared before use.
module top;
  parameter int A = B;
  parameter int B = 2;
endmodule
