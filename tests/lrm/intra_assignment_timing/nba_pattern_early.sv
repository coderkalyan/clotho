// Nonblocking: an assignment pattern target and its source are evaluated before the delay.
module t;
  byte m [0:1] = '{0, 0}, y = 0, b [0:1] = '{5, 6};
  int i = 0;
  initial begin
    '{m[i], y} <= #5 b;
    i = 1;
    b[1] = 9;
    #4 $display("t=4 %0d %0d %0d", m[0], m[1], y);
    #2 $display("t=6 %0d %0d %0d", m[0], m[1], y);
  end
endmodule
