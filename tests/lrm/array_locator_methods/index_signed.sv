// index is an int for a non-associative array, so index - 2 can be negative (7.12.4).
module top;
  int d[] = '{5, 6, 7};
  int r[$];
  initial begin
    r = d.find with (item.index - 2 < 0);
    r.sort();
    foreach (r[i]) $display("found %0d", r[i]);
  end
endmodule
