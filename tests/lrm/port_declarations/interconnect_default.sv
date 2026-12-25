// An interconnect port cannot have a default value.
module leaf(input wire a); endmodule
module m(input interconnect a = 1'b1); leaf u(a); endmodule module top; wire w; m u(w); endmodule
