// 21.3.4.3, Table 21-7: a floating-point number starts with an optional sign,
// either + or -.
module scan_sign;
  real a, b;
  integer code;
  initial begin
    code = $sscanf("+1.5 -2.5", "%f %f", a, b);
    $display("%0d %f %f", code, a, b);
  end
endmodule
