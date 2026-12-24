// 24.3: a module shall not read a program variable.
module top;
  initial #1 $display("x=%0d", u.x);
  p u();
endmodule

program p;
  int x = 3;
  initial #2;
endprogram
