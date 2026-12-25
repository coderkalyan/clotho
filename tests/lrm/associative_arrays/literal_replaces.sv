// 7.9.11: assigning a literal replaces the whole contents, even when it holds only
// a default, and a new default replaces an old one.
module top;
  int a[int];
  initial begin
    a[1] = 10;
    a[5] = 20;
    a = '{5: 50, 6: 60};
    $display("num %0d exists %0d values %0d %0d", a.num(), a.exists(1), a[5], a[6]);
    a = '{default: 3};
    $display("num %0d value %0d", a.num(), a[5]);
    a = '{1: 10, default: 4};
    $display("num %0d values %0d %0d", a.num(), a[1], a[5]);
  end
endmodule
