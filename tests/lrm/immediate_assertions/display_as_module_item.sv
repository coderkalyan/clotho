// A.1.4: of the system tasks only the four severity tasks may be called outside procedural code.
module top;
  parameter int N = 4;
  $display("N is %0d", N);
  initial $display("simulated");
endmodule
