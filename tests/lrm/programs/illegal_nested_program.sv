// 24.3: a program shall not contain a declaration of another program.
module top;
endmodule

program p;
  program inner; endprogram
  initial #1;
endprogram
