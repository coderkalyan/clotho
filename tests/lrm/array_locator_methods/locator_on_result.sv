// A locator on a result takes its indices from the result, not from the first array (7.12, 7.12.1).
module top;
  int q[$] = '{1, 9};
  int r[$];
  initial begin
    r = q.find(x) with (x > 5).find_first_index(y) with (y == 9);
    $display("size %0d index %0d", r.size(), r[0]);
  end
endmodule
