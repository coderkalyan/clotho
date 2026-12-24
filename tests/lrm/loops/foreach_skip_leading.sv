// 12.7.3: the first loop variable may be omitted; that dimension is not iterated.
module t;
  int a [2][3];

  initial begin
    foreach (a[, j]) $display("%0d", j);
  end
endmodule
