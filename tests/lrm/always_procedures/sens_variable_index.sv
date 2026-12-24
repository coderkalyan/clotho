// 9.2.2.2.1, 11.5.3: the longest static prefix of m[1][i] is m[1]. All of m[1]
// is in the list, selected by i or not; the rest of m is not.
module top;
  int m [4][4];
  int i, y;

  always_comb begin
    y = m[1][i];
    if ($time > 0) $display("run at %0d", $time);
  end

  initial begin
    #1 m[1][3] = 5;
    #1 m[2][0] = 5;
    #1 i = 3;
    #1 $display("y=%0d", y);
  end
endmodule
