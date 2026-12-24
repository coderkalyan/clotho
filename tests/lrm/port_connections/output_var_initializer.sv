// An initializer counts as a procedural assignment, so a variable driven by an
// output port cannot have one.
module child(output logic o);
  initial o = 1'b1;
endmodule

module top;
  logic v = 1'b0; child c(v);
endmodule
