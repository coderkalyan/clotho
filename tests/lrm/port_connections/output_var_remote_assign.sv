// A variable connected to an output port cannot be assigned from another module
// either. Both writers are on one line, so either may be reported.
module child(output logic o); initial o = 1'b1; endmodule module other; assign top.v = 1'b0; endmodule module top; logic v; child c(v); other r(); endmodule
