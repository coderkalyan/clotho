// unique_index returns one declared index for each value (7.12.1).
module top;
  int a[12:10] = '{7, 9, 7};
  int r[$];
  int sevens, nines;
  initial begin
    r = a.unique_index();
    foreach (r[i]) begin
      if (r[i] == 12 || r[i] == 10) sevens++;
      if (r[i] == 11) nines++;
    end
    $display("size %0d", r.size());
    $display("12 or 10: %0d", sevens);
    $display("11: %0d", nines);
  end
endmodule
