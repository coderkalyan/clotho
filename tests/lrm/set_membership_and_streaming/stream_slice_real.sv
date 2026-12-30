// 11.4.14.2: a constant slice_size shall be an integral expression.
module top;
  logic [15:0] a = 16'h1234;
  logic [15:0] r;
  initial r = {<<4.0{a}};
endmodule
