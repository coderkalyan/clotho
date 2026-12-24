// 23.3.2.2: an empty connection is a connection too, so it shall not be repeated.
module top;
  logic [1:0] x = 2'b01;
  pair u(.p(x), .q(), .q());
endmodule

module pair(input logic [1:0] p, input logic [1:0] q);
endmodule
