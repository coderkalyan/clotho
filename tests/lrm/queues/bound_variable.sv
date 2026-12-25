// 7.10, Syntax 7-4: the bound is a constant expression; a variable is not one.
module top;
  int n = 4;
  int q[$:n];

  initial $display("done %0d", n);
endmodule
