// 7.8.1: leading zeros beyond 64 bits are removed from a wildcard index too.
module top;
  int a[*];
  initial begin
    a[2'd3] = 1;
    a[70'd3] = 2;
    $display("num %0d", a.num());
    $display("value %0d", a[3]);
  end
endmodule
