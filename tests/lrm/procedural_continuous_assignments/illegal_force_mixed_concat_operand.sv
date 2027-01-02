// 10.6.2: one operand of a forced concatenation has mixed assignments.
module top;
  logic a = 1'b0;
  logic q;
  logic [1:0] p;
  assign p[0] = a;
  initial p[1] = 1'b1;
  initial force {p, q} = 3'b0; // illegal
endmodule
