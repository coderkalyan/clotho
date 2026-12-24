// 28.3.5: one instance identifier shall have only one range.
module top;
  logic [1:0] d = 2'b10;
  show u[0:1](d), u[2:3](d);
endmodule

module show(input logic [1:0] d);
endmodule
