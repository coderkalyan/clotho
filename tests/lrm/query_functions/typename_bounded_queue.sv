// 20.6.1 d, g: the bound of a queue is part of its dimension.
module top;
  int q[$:5];
  initial $display("%s", $typename(q));
endmodule
