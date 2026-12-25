// In a nested call the outer iterator and its index stay those of the outer array (7.12, 7.12.4).
module top;
  int m[3][3] = '{'{5, 0, 7}, '{8, 9, 2}, '{2, 1, 0}};
  int r[$];
  initial begin
    // Rows that contain their own row number.
    r = m.find_index(row) with (row.find_index(x) with (x == row.index).size() > 0);
    r.sort();
    foreach (r[i]) $display("row %0d", r[i]);
  end
endmodule
