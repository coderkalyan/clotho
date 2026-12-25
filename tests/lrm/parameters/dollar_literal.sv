// 6.20.7: $ itself, alone or with an operator, is legal in a queue select.
module top;
  int q [$] = '{1, 2, 3};
  initial $display("%0d %0d", q[$], q[$-1]);
endmodule
