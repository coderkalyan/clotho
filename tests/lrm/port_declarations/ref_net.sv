// A ref port must be a variable.
module m(ref wire x); endmodule module top; logic v; m u(v); endmodule
