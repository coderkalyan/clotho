// 28.12.4: the result of wired logic has the strength of the signals combined.
module top;
  wand a;
  wor o;
  assign (pull1, pull0) a = 1'b0;
  assign (pull1, pull0) a = 1'b1;
  assign (weak1, weak0) o = 1'b0;
  assign (weak1, weak0) o = 1'b1;
  initial #1 $display("%v %v", a, o);
endmodule
