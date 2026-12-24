// 4.9.6: the output of a single gate connects to a 1-bit net.
module top;
  wire [1:0] o;
  logic a;
  buf g1 (o, a);
endmodule
