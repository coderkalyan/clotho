// 6.20.7: outside a queue select, $ shall be a whole expression, so $-1 is no bound.
module top;
  int a;
  bit r;
  initial r = a inside {[1:$-1]};
endmodule
