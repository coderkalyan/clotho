// 12.7, Syntax 12-5: the array is a name, not a select of one of its rows.
module t;
  int a [2][3];

  initial begin
    foreach (a[1][j]) $display("%0d", j);
  end
endmodule
