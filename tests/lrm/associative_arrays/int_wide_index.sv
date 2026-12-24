// 7.8.4: every bit of a wide index type takes part in lookup and ordering.
module top;
  typedef bit [99:0] wide_t;
  int a[wide_t];
  wide_t k;
  initial begin
    a[100'h8_0000_0000_0000_0000_0000_0000] = 3;
    a[100'h1_0000_0000_0000_0005] = 2;
    a[100'h5] = 1;
    if (a.first(k))
      do $display("%0h %0d", k, a[k]); while (a.next(k));
  end
endmodule
