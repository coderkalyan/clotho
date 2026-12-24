// 11.4.14: the target of a stream shall be of a bit-stream type, which real is not.
module top;
  logic [63:0] a;
  real r;
  initial r = {>>{a}};
endmodule
