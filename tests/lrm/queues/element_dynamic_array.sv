// 7.10: a queue can hold dynamic arrays, each with its own size and its own copy of
// the pushed elements.
module top;
  int q[$][];
  int d[];

  initial begin
    d = new[2];
    d[0] = 1;
    d[1] = 2;
    q.push_back(d);
    d = new[3];
    q.push_back(d);
    q[1][2] = 7;
    $display("%0d: sizes %0d %0d", q.size(), q[0].size(), q[1].size());
    $display("%0d %0d %0d, source %0d", q[0][0], q[0][1], q[1][2], d[2]);
  end
endmodule
