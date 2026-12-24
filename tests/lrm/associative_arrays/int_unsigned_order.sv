// 7.8.4: an unsigned index type is ordered as unsigned.
module top;
  int a[int unsigned];
  int unsigned k;
  initial begin
    a[32'h8000_0000] = 1;
    a[5] = 2;
    a[-1] = 3;
    a[0] = 4;
    if (a.first(k))
      do $display("%0d", k); while (a.next(k));
  end
endmodule
