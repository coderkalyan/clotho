// 7.8.1: one value written in several sizes is one wildcard index.
module top;
  int a[*];
  initial begin
    a[2'd3] = 1;
    a[8'd3] = 2;
    $display("num %0d", a.num());
    $display("value %0d", a[3]);
    a.delete(5'd3);
    $display("after delete %0d", a.num());
  end
endmodule
