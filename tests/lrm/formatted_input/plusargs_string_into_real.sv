// 21.6: %s stores the remainder as a string without conversion, which a real cannot
// hold.
module plusargs_string_into_real;
  real a;
  integer code;
  initial code = $value$plusargs("V=%s", a);
endmodule
