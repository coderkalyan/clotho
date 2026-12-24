// Locators return a new queue and leave the array as it was (7.12.1).
module top;
  int q[$] = '{3, 1, 2, 1};
  int r[$];
  initial begin
    r = q.min();
    r = q.max();
    r = q.unique();
    r = q.unique_index();
    $display("size %0d", q.size());
    foreach (q[i]) $display("%0d", q[i]);
  end
endmodule
