// An inout port cannot be connected to an expression, unlike an input.
module child(inout wire p);
endmodule

module top;
  wire a, b;
  child c(a & b);
endmodule
