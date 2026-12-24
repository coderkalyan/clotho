// 11.4.3, Table 11-4: a negative base keeps its sign for odd exponents.
module test;
  logic signed [7:0] m2 = -8'sd2, m1 = -8'sd1, p2 = 8'sd2, p3 = 8'sd3;
  initial begin
    $display("-2 ** 3 = %0d", m2 ** p3);
    $display("-2 ** 2 = %0d", m2 ** p2);
    $display("-1 ** 3 = %0d", m1 ** p3);
    $display("-1 ** 2 = %0d", m1 ** p2);
  end
endmodule
