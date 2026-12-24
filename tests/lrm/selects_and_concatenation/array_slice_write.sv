// 7.4.6, 7.6: an indexed slice is a target; only its elements change, matched
// to the source from left to right.
module t;
  int down [4:1] = '{0, 0, 0, 0};
  int r    [0:1] = '{8, 9};
  int i = 1;
  initial begin
    down[i +: 2] = r;
    $display("%0d %0d %0d %0d", down[4], down[3], down[2], down[1]);
  end
endmodule
