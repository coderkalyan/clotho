module top;
  int a [0:3];
  int r [2];
  int s [2];
  int i;
  initial begin
    a = '{10, 11, 12, 13};
    s = '{7, 8};
    i = 3;
    r = a[i +: 2];
    $display("read past the end: %0d %0d", r[0], r[1]);
    a[i +: 2] = s;
    $display("write past the end: %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    i = -1;
    a[i +: 2] = s;
    $display("write before the start: %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    $finish;
  end
endmodule
