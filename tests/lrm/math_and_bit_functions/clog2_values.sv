// 20.8.1: ceiling of the log base 2, and 0 for 0.
module top;
  int n;
  initial begin
    for (n = 0; n <= 9; n++)
      $display("%0d %0d", n, $clog2(n));
  end
endmodule
