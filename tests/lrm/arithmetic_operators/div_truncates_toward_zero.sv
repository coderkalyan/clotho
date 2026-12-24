// 11.4.3: integer division truncates any fractional part toward zero.
module test;
  logic signed [7:0] p7 = 8'sd7, m7 = -8'sd7, p2 = 8'sd2, m2 = -8'sd2;
  initial begin
    $display("-7 / 2 = %0d", m7 / p2);
    $display("7 / -2 = %0d", p7 / m2);
    $display("-7 / -2 = %0d", m7 / m2);
  end
endmodule
