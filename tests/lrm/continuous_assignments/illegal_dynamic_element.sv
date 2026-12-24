// An element of a dynamic array cannot be written by a continuous assignment.
module top;
  logic a;
  logic d [];
  assign d[0] = a;
endmodule
