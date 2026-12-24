// If only one side of a port has a user-defined nettype, the port must be an
// input or an output, even when the data types match.
nettype logic logic_net;

module child(inout wire logic p);
endmodule

module top;
  logic_net n;
  child c(n);
endmodule
