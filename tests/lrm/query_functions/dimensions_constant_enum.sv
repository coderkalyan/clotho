// 20.7, 6.22.2: a query of an enum variable is a constant expression. An enum has
// no dimensions, so its $size is x.
module top;
  enum {A, B} e;
  localparam int N = $dimensions(e);
  localparam integer S = $size(e);
  initial $display("dimensions %0d size %0d", N, S);
endmodule
