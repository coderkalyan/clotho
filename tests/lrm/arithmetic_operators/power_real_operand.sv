// 11.4.3, Table 11-5: the result is real when either operand is real.
module test;
  int two = 2, nine = 9;
  real rtwo = 2.0, half = 0.5, m3 = -3.0;
  logic signed [2:0] m1 = -3'sd1;
  initial begin
    $display("2.0 ** -1 = %0.3f", rtwo ** m1);
    $display("9 ** 0.5 = %0.3f", nine ** half);
    $display("-3.0 ** 2.0 = %0.3f", m3 ** rtwo);
    $display("2 ** 2.0 / 8 = %0.3f", two ** rtwo / 8);
  end
endmodule
