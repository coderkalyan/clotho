// 11.4.11, Table 7-1: with an ambiguous condition, queues of one size are combined
// by element, and queues of different sizes give an empty queue.
module t;
  logic cx = 1'bx;
  int a[$] = '{1, 2, 3};
  int b[$] = '{1, 9, 3};
  int c[$] = '{1, 2};
  int r[$];
  initial begin
    r = cx ? a : b;
    $display("same size: size %0d", r.size());
    foreach (r[i]) $display("element %0d: %0d", i, r[i]);
    r = cx ? a : c;
    $display("different sizes: size %0d", r.size());
  end
endmodule
