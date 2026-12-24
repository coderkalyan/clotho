// 23.3.2.2: the port name shall be one specified in the module declaration.
module top;
  logic [1:0] x = 2'b01, y = 2'b10;
  pair u(.p(x), .q(y), .r(y));
endmodule

module pair(input logic [1:0] p, input logic [1:0] q);
endmodule
