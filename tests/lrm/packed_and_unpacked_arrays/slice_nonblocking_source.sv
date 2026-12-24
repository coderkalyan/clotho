// 7.4.5, 10.4.2: a nonblocking assignment takes the value of an indexed slice when the
// statement executes. Later changes of the position or of the array do not reach it.
module top;
  int q [0:7];
  int r [2];
  int i;
  initial begin
    for (int k = 0; k < 8; k++) q[k] = 10 + k;
    i = 5;
    r <= q[i +: 2];
    i = 0;
    q[5] = 99;
    #1 $display("%0d %0d", r[0], r[1]);
  end
endmodule
