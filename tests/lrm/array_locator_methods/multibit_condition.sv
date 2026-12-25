// Any nonzero value of the with expression is true, even or fractional (7.12.1, 12.4, 16.6).
module top;
  int q[$] = '{1, 4, 8};
  int p[$] = '{0, 1};
  int r[$];
  initial begin
    r = q.find(x) with (x & 12);
    r.sort();
    foreach (r[i]) $display("found %0d", r[i]);
    r = p.find(x) with (x * 0.25);
    $display("real: size %0d value %0d", r.size(), r[0]);
  end
endmodule
