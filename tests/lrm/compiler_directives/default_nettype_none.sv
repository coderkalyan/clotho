// Under `default_nettype none, nets with an explicit declaration and variables are
// legal, also as ports (22.8, 23.2.2.3).
`default_nettype none
module leaf(input wire a, input var logic c, output wire b, output logic q);
  assign b = !a;
  assign q = c;
endmodule
module t;
  wire a, b;
  logic q;
  assign a = 1'b0;
  leaf u(.a(a), .c(1'b1), .b(b), .q(q));
  initial #1 $display("%b %b", b, q);
endmodule
