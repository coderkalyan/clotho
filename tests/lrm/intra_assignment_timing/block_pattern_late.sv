// Blocking: an assignment pattern target is evaluated after the delay, its source before.
module t;
  byte m [0:1] = '{0, 0}, y, b [0:1] = '{5, 6};
  int i = 0;
  initial begin
    '{m[i], y} = #5 b;
    $display("%0d %0d %0d", m[0], m[1], y);
  end
  initial begin
    #2 i = 1;
    b[1] = 9;
  end
endmodule
