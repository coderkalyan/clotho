// 12.7.3: the loop variable takes the declared indices, which may be negative.
module t;
  int a [-1:1];

  initial
    foreach (a[i]) $display("%0d", i);
endmodule
