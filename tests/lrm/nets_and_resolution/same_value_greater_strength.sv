// 28.12.1: signals of like value give that value with the greater strength.
module top;
  wire a, b;
  assign (strong1, strong0) a = 1'b1;
  assign (weak1, weak0) a = 1'b1;
  assign (weak1, weak0) b = 1'b0;
  assign (pull1, pull0) b = 1'b0;
  initial #1 $display("%v %v", a, b);
endmodule
