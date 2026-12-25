// 7.12.2: the elements reordered are those of the array itself; subarrays move whole.
module top;
  int m[2:4][2] = '{'{1, 2}, '{3, 4}, '{5, 6}};
  initial begin
    m.reverse();
    foreach (m[i]) $display("row %0d: %0d %0d", i, m[i][0], m[i][1]);
  end
endmodule
