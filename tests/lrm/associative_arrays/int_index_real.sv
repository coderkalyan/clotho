// 7.8.4: an implicit cast from real to an integral index type is illegal.
module top;
  int a[int];
  real r;
  initial begin
    r = 2.6;
    a[r] = 1;
    $display("num %0d exists %0d", a.num(), a.exists(3));
  end
endmodule
