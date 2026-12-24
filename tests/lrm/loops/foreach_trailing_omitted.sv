// 12.7.3: trailing dimensions are not iterated, with or without their commas.
module t;
  int a [2][3];

  initial begin
    foreach (a[i]) $display("no comma %0d", i);
    foreach (a[i, ]) $display("comma %0d", i);
  end
endmodule
