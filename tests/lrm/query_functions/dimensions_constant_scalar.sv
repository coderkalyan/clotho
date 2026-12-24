// 20.7: a query of a scalar variable is a constant expression. A scalar has one
// dimension, [0:0].
module top;
  logic a;
  localparam int N = $dimensions(a);
  localparam int S = $size(a);
  initial $display("dimensions %0d size %0d", N, S);
endmodule
