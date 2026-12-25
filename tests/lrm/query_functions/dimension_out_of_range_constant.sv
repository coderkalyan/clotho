// 20.7: a constant expression can hold the x of an out-of-range dimension.
module top;
  logic [7:0] v;
  localparam integer N = $size(v, 2);
  initial $display("%0d", N);
endmodule
