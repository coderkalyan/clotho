// index is available to the comparing methods, for each element compared (7.12.4).
module top;
  int q[$] = '{9, 4, 6};
  int u[$] = '{3, 2, 9, 9};
  int r[$];
  int low, two, three;
  initial begin
    r = q.max(x) with (x.index);
    $display("max %0d", r[0]);
    // The compared values are 3, 3, 11 and 12.
    r = u.unique_index(v) with (v + v.index);
    foreach (r[i]) begin
      if (r[i] == 0 || r[i] == 1) low++;
      if (r[i] == 2) two++;
      if (r[i] == 3) three++;
    end
    $display("unique_index: size %0d, 0 or 1: %0d, 2: %0d, 3: %0d", r.size(), low, two, three);
  end
endmodule
