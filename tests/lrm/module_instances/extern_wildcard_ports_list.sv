// 23.5: a module declared with the ports .* has the port list of its extern declaration,
// in that order.
extern module sub(y, a, b);

module top;
  logic [7:0] p = 8'h33, q = 8'h11;
  wire [7:0] r;
  sub u(r, p, q);
  initial #1 $display("r=%h", r);
endmodule

module sub(.*);
  input [7:0] b, a;
  output [7:0] y;
  assign y = a - b;
endmodule
