// Nonblocking: the position of an unpacked array slice is evaluated before the delay.
module t;
  int a [0:3] = '{0, 0, 0, 0}, b [0:1] = '{1, 2};
  int i = 0;
  initial begin
    a[i +: 2] <= #5 b;
    i = 2;
    b[1] = 9;
    #4 $display("t=4 %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    #2 $display("t=6 %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
  end
endmodule
