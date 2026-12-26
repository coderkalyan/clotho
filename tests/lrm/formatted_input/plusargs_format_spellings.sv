// 21.6: uppercase, lowercase and leading 0 forms of the format strings are valid.
// The first call is the FREQ+%0F example of the clause.
module plusargs_format_spellings;
  real a;
  integer code;
  initial begin
    code = $value$plusargs("FREQ+%0F", a);
    $display("0F: %b %f", code != 0, a);
    code = $value$plusargs("FREQ+%F", a);
    $display("F: %b %f", code != 0, a);
    code = $value$plusargs("EXP=%E", a);
    $display("E: %b %f", code != 0, a);
    code = $value$plusargs("EXP=%0e", a);
    $display("0e: %b %f", code != 0, a);
    code = $value$plusargs("GEN=%G", a);
    $display("G: %b %f", code != 0, a);
    code = $value$plusargs("GEN=%0g", a);
    $display("0g: %b %f", code != 0, a);
  end
endmodule
