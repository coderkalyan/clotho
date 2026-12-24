// 12.7.3: the name must designate an array.
module t;
  real a;

  initial
    foreach (a[i]) $display("%0d", i);
endmodule
