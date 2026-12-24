// 24.3: a module shall not write a program variable.
module top;
  initial #1 u.x = 5;
  p u();
endmodule

program p;
  int x = 3;
  initial #2;
endprogram
