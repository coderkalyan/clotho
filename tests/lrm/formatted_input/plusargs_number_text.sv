// 21.6 with Table 21-7: the remainder may be any floating-point number of the table,
// whichever of %f, %e and %g converts it.
module plusargs_number_text;
  real a;
  integer code;
  initial begin
    code = $value$plusargs("EXP=%f", a);
    $display("f with exponent: %b %f", code != 0, a);
    code = $value$plusargs("EXP=%g", a);
    $display("g with exponent: %b %f", code != 0, a);
    code = $value$plusargs("DEC=%e", a);
    $display("e without exponent: %b %f", code != 0, a);
    code = $value$plusargs("INT=%f", a);
    $display("no point: %b %f", code != 0, a);
    code = $value$plusargs("FIRST=%f", a);
    $display("point first: %b %f", code != 0, a);
    code = $value$plusargs("LAST=%f", a);
    $display("point last: %b %f", code != 0, a);
    code = $value$plusargs("PLUS=%f", a);
    $display("plus sign: %b %f", code != 0, a);
  end
endmodule
