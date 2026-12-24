// 12.7.3: an array without elements gives no iteration. The right bound of an
// empty dynamic array or queue is -1 (20.7), which is not a downward range.
module t;
  int d [];
  int q [$];
  int m [int];
  string s;

  initial begin
    foreach (d[i]) $display("dynamic %0d", i);
    foreach (q[i]) $display("queue %0d", i);
    foreach (m[i]) $display("associative %0d", i);
    foreach (s[i]) $display("string %0d", i);
    $display("done");
  end
endmodule
