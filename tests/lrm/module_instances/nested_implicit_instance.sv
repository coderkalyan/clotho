// 23.4: a nested module without ports that is not instantiated explicitly is instantiated
// once, under its own name.
module top;
  module inner;
    int n = 7;
    initial #1 $display("inner runs");
  endmodule
  initial #2 $display("inner.n=%0d", inner.n);
endmodule
