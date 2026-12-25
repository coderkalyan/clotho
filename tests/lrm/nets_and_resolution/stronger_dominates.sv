// 28.12.1: the stronger of two opposite signals determines the result.
module top;
  wire a, b, c;
  assign (supply1, supply0) a = 1'b0;
  assign (strong1, strong0) a = 1'b1;
  assign (pull1, pull0) b = 1'b0;
  assign (strong1, strong0) b = 1'b1;
  assign (pull1, pull0) c = 1'b0;
  assign (weak1, weak0) c = 1'b1;
  initial #1 $display("%v %v %v", a, b, c);
endmodule
