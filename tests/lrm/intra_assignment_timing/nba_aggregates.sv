// Nonblocking: a whole array is copied before the delay.
module t;
  int a [0:1] = '{0, 0}, b [0:1] = '{1, 2};
  initial begin
    a <= #5 b;
    b[0] = 9;
    #4 $display("t=4 array %0d %0d", a[0], a[1]);
    #2 $display("t=6 array %0d %0d", a[0], a[1]);
  end
endmodule
