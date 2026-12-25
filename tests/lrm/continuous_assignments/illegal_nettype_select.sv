// An assignment cannot drive part of a net of a user-defined nettype.
module top;
  nettype logic [3:0] bus_t;
  logic a;
  bus_t n;
  assign n[0] = a;
endmodule
