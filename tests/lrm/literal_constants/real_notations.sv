// 5.7.2: decimal and scientific notation. The exponent symbol is e or E, may be
// signed, and does not need a decimal point before it.
module t;
  initial begin
    $display("%f", 9.0);
    $display("%f", 2394.26331);
    $display("%f", 1.2E12);
    $display("%f", 1.30e-2);
    $display("%f", 0.1e-0);
    $display("%f", 1.5e+3);
    $display("%f", 39e8);
    $display("%f", 29E-2);
  end
endmodule
