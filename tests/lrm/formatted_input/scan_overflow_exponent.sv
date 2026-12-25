// 21.3.4.3: the exponent is a string of digits without a limit. One that does not
// fit 32 bits (here 2**32 + 1) still makes a value too large for a real: +Inf.
module scan_overflow_exponent;
  real a;
  integer code;
  initial begin
    code = $sscanf("1e4294967297", "%f", a);
    $display("%0d %h", code, $realtobits(a));
  end
endmodule
