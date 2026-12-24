// 7.12.5: map() replaces the array's own elements, here whole rows, not their elements.
module top;
  int m[2][3] = '{'{1, 2, 3}, '{4, 5, 6}};
  int r[2];
  initial begin
    r = m.map(row) with (row.sum());
    $display("%0d %0d", r[0], r[1]);
  end
endmodule
