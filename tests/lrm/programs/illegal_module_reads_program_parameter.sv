// 24.6: a program's parameter is accessible only to programs.
module top;
  p u();
  initial $display("W=%0d", u.W);
endmodule

program p;
  parameter int W = 4;
  initial #1;
endprogram
