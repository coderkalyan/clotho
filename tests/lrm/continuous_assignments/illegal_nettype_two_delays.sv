// An assignment to a net of a user-defined nettype takes a single delay.
module top;
  nettype logic [3:0] bus_t;
  logic [3:0] a;
  bus_t n;
  assign #(2, 3) n = a;
endmodule
