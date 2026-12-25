// 12.7.1: either all or none of the control variables are declared in the loop.
module t;
  int x;

  initial begin
    for (x = 0, int y = 5; x < 3; x++, y--) $display("%0d %0d", x, y);
    $display("after %0d", x);
  end
endmodule
