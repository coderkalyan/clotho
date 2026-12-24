// find_index returns declared indices, not positions (7.12.1).
module top;
  int a[1:-2] = '{5, 8, 5, 8};
  int r[$];
  initial begin
    r = a.find_index(x) with (x == 8);
    r.sort();
    foreach (r[i]) $display("index %0d", r[i]);
  end
endmodule
