// 7.12.2: a with clause on reverse() is a compiler error.
module top;
  int m[2:4][2] = '{'{1, 2}, '{3, 4}, '{5, 6}};
  initial begin
    m.reverse() with (item[0]);
    foreach (m[i]) $display("row %0d: %0d %0d", i, m[i][0], m[i][1]);
  end
endmodule
