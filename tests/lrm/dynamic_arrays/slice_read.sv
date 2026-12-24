// 7.4.5, 7.4.6: reading a slice with constant bounds, also of one element, and with a
// variable position counting up or down from it.
module test;
  int d[];
  int f[2];
  int g[1];
  int i;
  initial begin
    d = new[5];
    d[0] = 10;
    d[1] = 11;
    d[2] = 12;
    d[3] = 13;
    d[4] = 14;
    f = d[1:2];
    $display("constant %0d %0d", f[0], f[1]);
    g = d[2:2];
    $display("one %0d", g[0]);
    i = 3;
    f = d[i +: 2];
    $display("up %0d %0d", f[0], f[1]);
    f = d[i -: 2];
    $display("down %0d %0d", f[0], f[1]);
  end
endmodule
