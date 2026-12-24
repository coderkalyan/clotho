// 20.7: a query of an int variable is a constant expression. An int is a packed
// array [31:0].
module top;
  int a;
  localparam int N = $dimensions(a);
  localparam int H = $high(a);
  initial $display("dimensions %0d high %0d", N, H);
endmodule
