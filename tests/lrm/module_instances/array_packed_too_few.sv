// 23.3.3.5: too few bits to connect all the instances is an error.
module top;
  logic [6:0] d = 7'b1_10_01_00;
  show u[3:0](d);
endmodule

module show(input logic [1:0] d);
endmodule
