// An element of a dynamic array can be read only in procedural blocks.
module top;
  logic d [];
  logic y;
  assign y = d[0];
endmodule
