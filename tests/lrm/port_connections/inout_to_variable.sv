// An inout port cannot be connected to a variable.
module child(inout wire p);
endmodule

module top;
  logic v;
  child c(v);
endmodule
