// 5.7.2: underscores are ignored in the integer part, the fraction, before the
// exponent symbol and in the exponent.
module t;
  initial begin
    $display("parts %f", 1_000.2_5);
    $display("exponent %f", 1.5e0_2);
    $display("before e %b", 236.123_763_e-12 == 236.123763e-12);
  end
endmodule
