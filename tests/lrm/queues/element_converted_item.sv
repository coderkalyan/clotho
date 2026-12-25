// 10.10, 7.6: in a concatenation for a queue of queues, a dynamic array is assignment
// compatible with the element type, so it is one element and is converted to a queue.
module top;
  int nq[$][$];
  int d[] = '{7, 8};

  initial begin
    nq = {nq, d};
    nq = {nq, d};
    $display("%0d: sizes %0d %0d last %0d %0d", nq.size(), nq[0].size(), nq[1].size(),
             nq[1][0], nq[1][1]);
  end
endmodule
