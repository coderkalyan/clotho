// 21.3.4.3: the maximum field width applies to a floating-point field.
module top;
  integer code;
  real a, b;
  initial begin
    code = $sscanf("1.525", "%3f%f", a, b);
    $display("%0d %f %f", code, a, b);
  end
endmodule
