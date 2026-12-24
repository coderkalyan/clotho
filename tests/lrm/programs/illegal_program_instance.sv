// 24.3: a program shall not contain an instance of another program.
module top;
endmodule

program other;
  initial #1;
endprogram

program p;
  other o1();
  initial #1;
endprogram
