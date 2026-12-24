// If one side of a port has a user-defined nettype, the data types must match.
// Assignment compatibility, as between real and int, is not enough.
nettype real real_net;

module child(input var int p);
endmodule

module top;
  real_net n;
  child c(n);
endmodule
