// 20.10.1, A.1.7: a program may hold an elaboration severity task; this one is not selected.
program prog #(parameter int N = 8) ();
  if (N > 4) $error("N is %0d", N);
  initial $display("N=%0d", N);
endprogram
module top;
  prog #(.N(4)) p ();
endmodule
