// 28.12.1, 28.12.4: wired logic decides between equal strengths only; a stronger 1 beats a
// 0 on a wand, and a stronger 0 beats a 1 on a wor.
module top;
  wand a;
  wor o;
  assign (weak1, weak0) a = 1'b0;
  assign (strong1, strong0) a = 1'b1;
  assign (weak1, weak0) o = 1'b1;
  assign (strong1, strong0) o = 1'b0;
  initial #1 $display("%v %v", a, o);
endmodule
