// 7.5.1: the size argument sets the size; a longer initialization array is truncated
// and a shorter one is padded with default values.
module test;
  int f[3];
  int none[];
  int d[];
  initial begin
    f[0] = 2;
    f[1] = 3;
    f[2] = 4;
    d = new[3](f);
    $display("%0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
    d = new[2](f);
    $display("%0d: %0d %0d", d.size(), d[0], d[1]);
    d = new[4](f);
    $display("%0d: %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3]);
    d = new[2](none);
    $display("%0d: %0d %0d", d.size(), d[0], d[1]);
  end
endmodule
