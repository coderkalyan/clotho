// 23.3.2.2: the order of named connections is irrelevant.
module top;
  logic [1:0] x = 2'b01, y = 2'b10;
  pair u(.q(y), .p(x));
  initial #1 $display("p=%b q=%b", u.p, u.q);
endmodule

module pair(input logic [1:0] p, input logic [1:0] q);
endmodule
