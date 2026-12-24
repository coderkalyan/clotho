// 9.2.2.2: a variable within a concatenation on the left-hand side is assigned.
module top;
  logic a;
  logic c, y; always_comb y = a; initial {c, y} = 2'b00;
endmodule
