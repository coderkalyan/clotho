// 11.8.1, 11.4.7: comparison, reduction and logical results are 1 bit and
// unsigned, so they are zero-extended and make the sum they are in unsigned.
module test;
  logic signed [7:0] m1 = -8'sd1, m2 = -8'sd2, s0 = 8'sd0;
  logic [15:0] r;
  initial begin
    r = m2 + (m1 == m1);
    $display("-2 + (m1 == m1): %h", r);
    r = m2 + (m2 < m1);
    $display("-2 + (m2 < m1): %h", r);
    r = m2 + (&m1);
    $display("-2 + (&m1): %h", r);
    r = m2 + (m1 && m1);
    $display("-2 + (m1 && m1): %h", r);
    r = m2 + (!s0);
    $display("-2 + (!0): %h", r);
  end
endmodule
