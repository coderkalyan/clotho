// 11.4.13 (Syntax 11-3): a range_list has at least one value_range.
module top;
  int a;
  bit r;
  initial r = a inside {};
endmodule
