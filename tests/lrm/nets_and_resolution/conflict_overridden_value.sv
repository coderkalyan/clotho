// 28.12.1: a stronger third driver dominates two weaker ones that conflict.
module top;
  wire a, b;
  assign (weak1, weak0) a = 1'b1;
  assign (weak1, weak0) a = 1'b0;
  assign (pull1, pull0) a = 1'b1;
  assign (pull1, pull0) b = 1'b0;
  assign (weak1, weak0) b = 1'b1;
  assign (weak1, weak0) b = 1'b0;
  initial #1 $display("%b %b", a, b);
endmodule
