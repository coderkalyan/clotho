// Two input ports cannot both write one variable.
module m(a, a); input a; logic a; endmodule module top; m u(1'b0, 1'b1); endmodule
