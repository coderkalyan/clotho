// 7.4.6: writing a slice changes the selected elements only and does not resize the array.
module test;
  int d[];
  int f[2];
  int i;
  initial begin
    d = new[5];
    f[0] = 8;
    f[1] = 9;
    d[0:1] = f;
    $display("%0d: %0d %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3], d[4]);
    i = 4;
    d[i -: 2] = f;
    $display("%0d: %0d %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3], d[4]);
    i = 1;
    d[i +: 2] = f;
    $display("%0d: %0d %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3], d[4]);
  end
endmodule
