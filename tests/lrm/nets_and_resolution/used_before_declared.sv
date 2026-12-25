// 6.5: a variable read above its declaration.
module top;
  wire w;
  assign w = later;
  logic later;
endmodule
