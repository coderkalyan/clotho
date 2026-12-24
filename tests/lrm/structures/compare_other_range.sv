// 11.2.2, 6.22.2, 7.6: arrays of equal size and element type can be compared
// although their bounds differ. Elements correspond from left to right.
module t;
  int x[0:2];
  int y[3:1];

  initial begin
    x[0] = 1;
    x[1] = 2;
    x[2] = 3;
    y = x;
    $display("same order %b", x == y);
    y[3] = 3;
    y[1] = 1;
    $display("reversed %b", x == y);
  end
endmodule
