// 12.7.3: the loop variable is local to the loop and hides an outer one.
module t;
  int i;
  int a [2];

  initial begin
    i = 42;
    foreach (a[i]) $display("in %0d", i);
    $display("after %0d", i);
  end
endmodule
