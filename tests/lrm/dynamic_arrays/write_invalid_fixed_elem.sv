// 7.4.5: a write past the end of a fixed-size subarray does nothing; it does not reach
// into the next subarray.
module test;
  int d[][2];
  int i;
  initial begin
    d = new[2];
    d[1][0] = 3;
    i = 2;
    d[0][i] = 9;
    $display("%0d %0d %0d %0d", d[0][0], d[0][1], d[1][0], d[1][1]);
  end
endmodule
