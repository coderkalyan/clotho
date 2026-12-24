// An interconnect port cannot be signed.
module leaf(inout wire [3:0] w); assign w = 4'h5; endmodule
module m(a); inout interconnect signed [3:0] a; leaf u(a); endmodule module top; wire [3:0] w; m u(w); endmodule
