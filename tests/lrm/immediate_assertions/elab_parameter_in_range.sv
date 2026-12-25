// 20.10.1: the check sees the actual parameter values of each instance, not the default, which is bad here.
module child #(parameter int N = 0) ();
  if ((N < 1) || (N > 8))
    $error("Parameter N has an invalid value of %0d", N);
  initial #N $display("N=%0d", N);
endmodule
module top;
  child #(.N(1)) u1 ();
  child #(.N(8)) u8 ();
endmodule
