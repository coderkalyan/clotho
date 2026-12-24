// 28.3.6: three bits do not connect four instances.
module top;
  wire [2:0] o;
  logic [3:0] a;
  buf g [3:0] (o, a);
endmodule
