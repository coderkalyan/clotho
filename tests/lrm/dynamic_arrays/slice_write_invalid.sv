// 7.4.5: writing a slice that lies wholly outside the array, or whose position has x
// bits, does nothing.
module test;
  int d[];
  int f[2];
  integer i;
  initial begin
    d = new[2];
    d[0] = 1;
    d[1] = 2;
    f[0] = 8;
    f[1] = 9;
    i = 2;
    d[i +: 2] = f;
    $display("%0d: %0d %0d", d.size(), d[0], d[1]);
    i = -2;
    d[i +: 2] = f;
    $display("%0d: %0d %0d", d.size(), d[0], d[1]);
    i = 'x;
    d[i +: 2] = f;
    $display("%0d: %0d %0d", d.size(), d[0], d[1]);
  end
endmodule
