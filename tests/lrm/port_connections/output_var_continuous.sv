// A variable connected to an output port cannot also have a continuous
// assignment, though a net could.
module child(output logic o);
  initial o = 1'b1;
endmodule

module top;
  logic v; child c(v); assign v = 1'b0;
endmodule
