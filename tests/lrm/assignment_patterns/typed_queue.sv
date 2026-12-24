// 10.9: a typed pattern of a queue type has the size of the pattern.
module top;
  typedef int qi_t [$];
  qi_t q = '{1, 2};
  initial $display("%0d %0d", q == qi_t'{1, 2}, q == qi_t'{1, 2, 3});
endmodule
