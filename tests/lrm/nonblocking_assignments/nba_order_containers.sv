// 4.6 b), 10.4.2, 9.4.5, 9.4.2: updates of a whole dynamic array, a whole queue and a
// variable have one order.
module top;
  int d [];
  int q [$];
  int d_src [] = '{1, 2, 3};
  int q_src [$] = {4, 5};
  logic a = 0;
  int p = 0, r = 0, t = 0, w = 0;

  initial begin
    p <= @(d.size()) 1;
    p <= @(posedge a) 2;
    r <= @(posedge a) 1;
    r <= @(q.size()) 2;
    #1 d <= d_src;
    a <= 1;
    q <= q_src;
    #1 $display("dynamic array, variable, queue %0d %0d", p, r);

    d.delete();
    q.delete();
    a = 0;
    t <= @(q.size()) 1;
    t <= @(posedge a) 2;
    w <= @(posedge a) 1;
    w <= @(d.size()) 2;
    #1 q <= q_src;
    a <= 1;
    d <= d_src;
    #1 $display("queue, variable, dynamic array %0d %0d", t, w);
  end
endmodule
