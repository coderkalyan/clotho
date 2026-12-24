// 7.12.2: rsort() orders by the with expression, descending. The keys are 1, 9 and 2.
module top;
  int q[$] = '{31, 19, 22};
  initial begin
    q.rsort() with (item % 10);
    $write("q:");
    foreach (q[i]) $write(" %0d", q[i]);
    $display;
  end
endmodule
