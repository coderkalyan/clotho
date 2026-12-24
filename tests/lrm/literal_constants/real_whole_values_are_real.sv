// 5.7.2: fixed-point and exponent formats have type real even when the value is a
// whole number, so these divisions are real.
module t;
  initial begin
    $display("fixed %f", 5.0 / 2);
    $display("exponent %f", 5e0 / 2);
  end
endmodule
