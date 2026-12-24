// An output port needs a net or variable, or a concatenation of them, to drive.
module child(output wire o);
  assign o = 1'b1;
endmodule

module top;
  wire a, b;
  child c(a & b);
endmodule
