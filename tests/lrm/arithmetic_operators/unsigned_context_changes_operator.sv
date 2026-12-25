// 11.8.1, 11.8.2, 11.4.10: one unsigned operand, next to the operator or
// elsewhere in the expression, makes a division or >>> an unsigned one.
module test;
  logic signed [7:0] m128 = 8'sh80, s2 = 8'sd2, m16 = -8'sd16;
  logic        [7:0] u0 = 8'd0, u16 = 8'd16;
  initial begin
    $display("-128 / 2 = %h", m128 / s2);
    $display("-16 / unsigned 16 = %h", m16 / u16);
    $display("-128 / 2 + u0 = %h", m128 / s2 + u0);
    $display("-128 >>> 1 = %h", m128 >>> 1);
    $display("(-128 >>> 1) + u0 = %h", (m128 >>> 1) + u0);
  end
endmodule
