// 23.3.2.2: the port name cannot be a bit-select of a port.
module top;
  logic [1:0] x = 2'b01, y = 2'b10;
  pair u(.p[0](x[0]), .q(y));
endmodule

module pair(input logic [1:0] p, input logic [1:0] q);
endmodule
