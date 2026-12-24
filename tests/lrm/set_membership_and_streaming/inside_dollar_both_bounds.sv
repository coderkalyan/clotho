// 11.4.13 (Syntax 11-3), 6.20.7: only one bound of a range may be $.
module top;
  int a;
  bit r;
  initial r = a inside {[$:$]};
endmodule
