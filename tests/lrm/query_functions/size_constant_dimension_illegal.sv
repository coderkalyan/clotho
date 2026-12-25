// 20.7: in a constant expression the dimension has to be constant.
module top;
  logic [16:1] Ram [0:9];
  int d;
  localparam int N = $size(Ram, d);
endmodule
