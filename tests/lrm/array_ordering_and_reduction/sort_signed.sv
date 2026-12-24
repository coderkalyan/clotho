// 7.12.2, 11.4.4: a signed 4-state element type is compared as signed; repeats are kept.
module top;
  logic signed [7:0] q[$] = '{5, -3, 0, -3, -10, 7};
  int y;
  initial begin
    q.sort;
    $write("sort:");
    foreach (q[i]) $write(" %0d", q[i]);
    $display;
    q.rsort;
    $write("rsort:");
    foreach (q[i]) $write(" %0d", q[i]);
    $display;
  end
endmodule
