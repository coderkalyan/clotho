// 12.7.3: the loop ends after the last index, even when no int is larger.
module t;
  bit a [2147483646:2147483647];

  initial begin
    foreach (a[i]) $display("%0d", i);
    $display("done");
  end
endmodule
