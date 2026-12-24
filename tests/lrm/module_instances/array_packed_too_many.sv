// 23.3.3.5: too many bits to connect all the instances is an error.
module top;
  logic [8:0] d = 9'b0_11_10_01_00;
  show u[3:0](d);
endmodule

module show(input logic [1:0] d);
endmodule
