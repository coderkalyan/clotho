// Nonblocking: a whole queue or dynamic array is a legal target, copied before the delay.
module t;
  int q [$] = '{9}, r [$] = '{1, 2};
  int d [] = '{9}, e [] = '{3, 4};
  initial begin
    q <= #2 r;
    d <= #2 e;
    r.push_back(5);
    r[0] = 8;
    e = '{7};
    #1 $display("t=1 queue %0d: %0d", q.size(), q[0]);
    $display("t=1 array %0d: %0d", d.size(), d[0]);
    #2 $display("t=3 queue %0d: %0d %0d", q.size(), q[0], q[1]);
    $display("t=3 array %0d: %0d %0d", d.size(), d[0], d[1]);
  end
endmodule
