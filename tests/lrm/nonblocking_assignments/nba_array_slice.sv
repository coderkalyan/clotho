// 10.4, 10.4.2: a slice target is placed when the statement executes, and its
// update leaves the elements outside the slice alone.
module top;
  int s [0:3];
  int d [0:4];
  int i;

  initial begin
    s = '{1, 2, 3, 4};
    d = '{0, 0, 0, 0, 0};
    i = 1;
    d[i +: 2] <= s[1:2];
    i = 3;
    d[4] = 8;
    #1 $display("%0d %0d %0d %0d %0d", d[0], d[1], d[2], d[3], d[4]);
  end
endmodule
