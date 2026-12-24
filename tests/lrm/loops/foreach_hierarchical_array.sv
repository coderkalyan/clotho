// 12.7: the array name may be hierarchical.
module child;
  int a [2:1] = '{7, 8};
endmodule

module t;
  child u ();

  initial
    foreach (u.a[i]) $display("%0d %0d", i, u.a[i]);
endmodule
