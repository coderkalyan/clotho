// 24.5: a module shall not disable a named block of a program.
module top;
  p u();
  initial #1 disable u.work;
endmodule

program p;
  initial begin : work
    #5;
  end
endprogram
