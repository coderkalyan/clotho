// 7.8.4: a signed index type is ordered as signed.
module top;
  typedef bit signed [4:1] snib_t;
  int a[snib_t];
  snib_t k;
  initial begin
    a[3] = 1;
    a[-8] = 2;
    a[0] = 3;
    a[-1] = 4;
    a[7] = 5;
    if (a.first(k))
      do $display("%0d", k); while (a.next(k));
  end
endmodule
