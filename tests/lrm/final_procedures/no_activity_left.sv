// The simulation ends because nothing is left to do; no $finish is called.
module top;
  int v = 0;

  initial #7 v = 3;

  final $display("final v=%0d t=%0d", v, $time);
endmodule
