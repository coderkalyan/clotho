// 7.12.3, Table 11-1: sum() and product() work in real for a real expression or element type.
module top;
  int a[] = '{1, 2, 4};
  real b[] = '{1.5, 2.0};
  real none[];
  real r;
  initial begin
    r = a.sum() with (item * 0.5);
    $display("real expression: %.2f", r);
    r = b.sum();
    $display("real elements, sum: %.2f", r);
    r = b.product();
    $display("real elements, product: %.2f", r);
    r = none.product();
    $display("no real elements, product: %.2f", r);
  end
endmodule
