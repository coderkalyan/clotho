// 23.10.1: a defparam may set a parameter of a program instance.
program p #(parameter int N = 1);
  initial $display("%0d", N);
endprogram
module top;
  p u();
  defparam u.N = 7;
endmodule
