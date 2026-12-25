// 10.10, 7.6, 7.10.2.7: a dynamic array is one element in a concatenation for a queue of
// dynamic arrays, and is converted when it is pushed onto a queue of queues.
module top;
  int q[$][];
  int nq[$][$];
  int d[] = '{1, 2, 3};

  initial begin
    q = {q, d};
    q = {q, d};
    $display("concatenated %0d: sizes %0d %0d last %0d", q.size(), q[0].size(), q[1].size(),
             q[1][2]);
    nq.push_back(d);
    nq[0].push_back(4);
    $display("converted %0d: size %0d: %0d %0d", nq.size(), nq[0].size(), nq[0][0], nq[0][3]);
    $display("source %0d", d.size());
  end
endmodule
