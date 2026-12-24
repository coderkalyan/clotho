// 24.3: a program shall not contain an always procedure.
module top;
  bit a;
endmodule

program p;
  always @(top.a) $display("a=%b", top.a);
  initial #1;
endprogram
