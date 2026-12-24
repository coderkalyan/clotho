// 7.5.1, 7.6: initialization follows the left-to-right order of the source, so element 0
// comes from the left bound of a descending array, and truncation drops the right end.
module test;
  int f[2:0];
  int d[];
  initial begin
    f[2] = 10;
    f[1] = 20;
    f[0] = 30;
    d = new[3](f);
    $display("%0d %0d %0d", d[0], d[1], d[2]);
    d = new[2](f);
    $display("%0d %0d", d[0], d[1]);
  end
endmodule
