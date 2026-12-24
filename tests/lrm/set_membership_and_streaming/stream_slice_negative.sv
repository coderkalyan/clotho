// 11.4.14.2: a negative constant slice_size is an error.
module top;
  localparam int W = 8;
  logic [31:0] a;
  logic [31:0] r;
  initial r = {<<(W - 16){a}};
endmodule
