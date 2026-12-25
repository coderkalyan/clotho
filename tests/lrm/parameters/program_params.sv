// 6.20.1, 23.10: a program has a parameter port list, set by its instance.
program p #(parameter int N = 1, type T = byte);
  initial $display("%0d %0d", N, $bits(T));
endprogram
module top;
  p #(.N(5), .T(int)) u();
endmodule
