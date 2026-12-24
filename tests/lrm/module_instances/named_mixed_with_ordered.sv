// 23.3.2: the connections of an instance are all by order or all by name.
module top;
  logic [1:0] x = 2'b01, y = 2'b10;
  pair u(x, .q(y));
endmodule

module pair(input logic [1:0] p, input logic [1:0] q);
endmodule
