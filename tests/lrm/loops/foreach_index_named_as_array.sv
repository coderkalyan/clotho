// 12.7.3: no loop variable, not only the first, may have the array's name.
module t;
  int a [2][3];

  initial
    foreach (a[i, a]) $display("%0d", i);
endmodule
