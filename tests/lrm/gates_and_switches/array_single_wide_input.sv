// 28.3.6: by ruling, an array of one instance needs an exact fit, unlike a single gate.
module top;
  wire o;
  logic [1:0] a;
  buf g [0:0] (o, a);
endmodule
