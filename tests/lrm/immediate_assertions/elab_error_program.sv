// 20.10.1, A.1.7: an elaboration severity task in a program executes.
program prog #(parameter int N = 4) ();
  if (N > 4) $error("N is %0d", N);
  initial $display("N=%0d", N);
endprogram
module top;
  prog #(.N(5)) p ();
endmodule
