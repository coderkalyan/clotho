// 21.6 with 6.12.1: if the remainder is not entirely one number of the conversion,
// the variable is written with 'bx, which a real holds as 0.0. White space before
// the number is not part of it. The function still returns a nonzero integer.
module plusargs_illegal_text_real;
  real a;
  integer code;
  initial begin
    a = 7.0;
    code = $value$plusargs("TAIL=%f", a);
    $display("letters after number: %b %f", code != 0, a);
    a = 7.0;
    code = $value$plusargs("WORD=%f", a);
    $display("letters only: %b %f", code != 0, a);
    a = 7.0;
    code = $value$plusargs("EXP=%f", a);
    $display("unfinished exponent: %b %f", code != 0, a);
    a = 7.0;
    code = $value$plusargs("UNDER=%f", a);
    $display("underscore: %b %f", code != 0, a);
    a = 7.0;
    code = $value$plusargs("INF=%f", a);
    $display("inf: %b %f", code != 0, a);
    a = 7.0;
    code = $value$plusargs("BLANK=%f", a);
    $display("blank before number: %b %f", code != 0, a);
    a = 7.0;
    code = $value$plusargs("POINT=%d", a);
    $display("point under d: %b %f", code != 0, a);
  end
endmodule
