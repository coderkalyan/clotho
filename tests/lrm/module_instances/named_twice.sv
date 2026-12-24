// 23.3.2.2: a port shall not be connected more than once.
module top;
  logic [1:0] x = 2'b01, y = 2'b10;
  pair u(.p(x), .q(y), .p(y));
endmodule

module pair(input logic [1:0] p, input logic [1:0] q);
endmodule
