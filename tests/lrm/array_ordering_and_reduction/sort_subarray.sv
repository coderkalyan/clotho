// 7.12.2: sorting one subarray reorders that subarray in place and no other.
module top;
  int m[2][3] = '{'{3, 1, 2}, '{9, 7, 8}};
  initial begin
    m[1].sort();
    foreach (m[i]) $display("row %0d: %0d %0d %0d", i, m[i][0], m[i][1], m[i][2]);
  end
endmodule
