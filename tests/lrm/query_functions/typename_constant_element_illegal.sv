// 20.6.1: a constant $typename cannot refer to an element of a dynamic object.
module top;
  byte q[$];
  localparam string N = $typename(q[0]);
endmodule
