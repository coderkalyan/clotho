// 7.8: a wildcard array is indexed by integral expressions of arbitrary size.
module top;
  int a[*];
  initial begin
    a[5] = 1;
    a[100'h1_0000_0000_0000_0005] = 2;
    $display("num %0d", a.num());
    $display("narrow %0d", a[5]);
    $display("wide %0d", a[72'h1_0000_0000_0000_0005]);
  end
endmodule
