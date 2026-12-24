// 12.7.3: the loop variable is not visible after the loop.
module t;
  int a [2];

  initial begin
    foreach (a[i]) $display("in %0d", i);
    $display("after %0d", i);
  end
endmodule
