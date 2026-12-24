// 7.9.9, 6.22.2: index types need only be equivalent, not written the same way.
module top;
  int a[int];
  int b[bit signed [0:31]];
  initial begin
    b[4] = 40;
    a = b;
    $display("num %0d value %0d", a.num(), a[4]);
    $display("== %0d", a == b);
  end
endmodule
