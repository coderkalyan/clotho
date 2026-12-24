// 11.8.2: a comparison is signed only when both operands are, whatever the
// sign of the expression around it.
module test;
  logic signed [3:0] m1n = -4'sd1;
  logic signed [7:0] m1 = -8'sd1, s2 = 8'sd2;
  logic        [7:0] u1 = 8'd1, u15 = 8'd15, u0 = 8'd0;
  initial begin
    $display("-1 < 2 signed: %b", m1 < s2);
    $display("-1 < 1 unsigned: %b", m1 < u1);
    $display("-1 == -1 signed: %b", m1n == m1);
    $display("4-bit -1 == 15 unsigned: %b", m1n == u15);
    $display("signed inside unsigned: %0d", u0 + (m1 < s2));
  end
endmodule
