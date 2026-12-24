// 11.3.6: an assignment to a queue yields the whole queue, as a value and not as an alias.
module top;
  int q[$], r[$];
  initial begin
    r = (q = '{1, 2, 3});
    q[0] = 9;
    $display("q=%0d %0d %0d", q[0], q[1], q[2]);
    $display("r=%0d %0d %0d size=%0d", r[0], r[1], r[2], r.size());
  end
endmodule
