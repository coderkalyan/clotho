// 23.3.2.3: .name needs equivalent types of the signal and the port, also on an array of
// instances. It cannot split a vector over them.
module top;
  logic [7:0] d = 8'b11_10_01_00;
  show u[3:0](.d);
endmodule

module show(input logic [1:0] d);
endmodule
