// 12.7.3: an array of reals has its unpacked dimension to iterate over.
module t;
  real a [2];

  initial
    foreach (a[i]) $display("%0d", i);
endmodule
