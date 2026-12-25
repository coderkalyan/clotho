// 7.5.1, 7.6: a slice is an array, so it can be the initialization expression.
module test;
  int a[];
  int d[];
  initial begin
    a = new[4];
    a[0] = 1;
    a[1] = 2;
    a[2] = 3;
    a[3] = 4;
    d = new[3](a[1:2]);
    $display("%0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
  end
endmodule
