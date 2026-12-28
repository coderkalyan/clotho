// 10.10: an item that is compatible neither with an element nor, by its own elements, with one is illegal.
module top;
  int q [$];
  string s = "x";
  initial q = {1, s};
endmodule
