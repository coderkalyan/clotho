// 23.10.1: a module may override a program's parameter with a defparam, although
// it may not read the parameter.
module top;
  p u();
  defparam u.W = 8;
endmodule

program p;
  parameter int W = 4;
  initial $display("W=%0d", W);
endprogram
