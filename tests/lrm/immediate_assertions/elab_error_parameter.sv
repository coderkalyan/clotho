// 20.10.1: $error executes for the one instance whose parameter is out of range, and stops the design.
module child #(parameter int N = 1) ();
  if ((N < 1) || (N > 8))
    $error("Parameter N has an invalid value of %0d", N);
  initial #N $display("N=%0d", N);
endmodule
module top;
  child #(.N(8)) u8 ();
  child #(.N(9)) u9 ();
endmodule
