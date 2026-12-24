// 12.7.3: there cannot be more loop variables than dimensions.
module t;
  real a [2];

  initial
    foreach (a[i, j]) $display("%0d", i);
endmodule
