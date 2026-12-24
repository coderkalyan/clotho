// A variable connected to an output port cannot also be assigned by a procedure.
// The connection and the assignment share a line, so either may be reported.
module child(output logic o);
  initial o = 1'b1;
endmodule

module top;
  logic v; child c(v); initial v = 1'b0;
endmodule
