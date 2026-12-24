// 24.3: the declarations that a program may not contain are legal in a module.
module top;
  module inner; initial #1 $display("module"); endmodule
  interface ibus; int v = 2; endinterface
  program np; initial #3 $display("program"); endprogram
  ibus b1();
  initial #2 $display("interface=%0d", b1.v);
endmodule
