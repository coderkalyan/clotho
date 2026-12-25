// The elements of a two-dimensional array are its rows, not its integers (7.12.1, 7.6).
module top;
  typedef int row_t[3];
  int m[2][3] = '{'{1, 2, 3}, '{9, 5, 6}};
  row_t r[$];
  int k[$];
  initial begin
    r = m.find(row) with (row[0] > row[2]);
    $display("size %0d row %0d %0d %0d", r.size(), r[0][0], r[0][1], r[0][2]);
    k = m.find_index(row) with (row[1] == 5);
    $display("size %0d index %0d", k.size(), k[0]);
  end
endmodule
