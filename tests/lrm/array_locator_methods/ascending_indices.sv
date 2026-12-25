// An ascending range that does not start at 0 also gives declared indices (7.12.1, 7.12.4).
module top;
  int b[3:7] = '{10, 40, 20, 40, 30};
  int r[$];
  int forties, others;
  initial begin
    r = b.find_index(x) with (x == 40);
    r.sort();
    $display("find_index: size %0d values %0d %0d", r.size(), r[0], r[1]);
    r = b.find_first_index(x) with (x > 15);
    $display("find_first_index %0d", r[0]);
    r = b.find_last_index(x) with (x > 15);
    $display("find_last_index %0d", r[0]);
    r = b.find(x) with (x.index == 5);
    $display("index 5: size %0d value %0d", r.size(), r[0]);
    r = b.unique_index();
    foreach (r[i]) begin
      if (r[i] == 4 || r[i] == 6) forties++;
      if (r[i] == 3 || r[i] == 5 || r[i] == 7) others++;
    end
    $display("unique_index: size %0d, 4 or 6: %0d, 3 5 7: %0d", r.size(), forties, others);
  end
endmodule
