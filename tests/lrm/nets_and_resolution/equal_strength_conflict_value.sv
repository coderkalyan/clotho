// 28.12.2: equal strengths and opposite values give x.
module top;
  wire a, b;
  assign (weak1, weak0) a = 1'b1;
  assign (weak1, weak0) a = 1'b0;
  assign (supply1, supply0) b = 1'b0;
  assign (supply1, supply0) b = 1'b1;
  initial #1 $display("%b %b", a, b);
endmodule
