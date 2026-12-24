// A ref port is a variable, but can have neither a default nor an initial value.
module m(ref int x = 5); endmodule module top; int v; m u(v); endmodule
