module top;
  int x [2];
  int y [2];
  int a [0:3];
  assign a[0:1] = x;
  assign a[2:3] = y;
  initial begin
    x = '{1, 2};
    y = '{3, 4};
    #1 $display("%0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    y[0] = 5;
    #1 $display("%0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    $finish;
  end
endmodule
