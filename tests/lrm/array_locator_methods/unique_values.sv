// unique returns one entry for each value found, repeated values included (7.12.1).
module top;
  int q[$] = '{3, 5, 3, 8};
  int r[$];
  initial begin
    r = q.unique();
    r.sort();
    foreach (r[i]) $display("value %0d", r[i]);
  end
endmodule
