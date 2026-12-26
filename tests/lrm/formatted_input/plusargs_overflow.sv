// 21.6 with 21.3.4.3: a number too large for the real or shortreal variable is
// stored as +Inf or -Inf.
module plusargs_overflow;
  real a;
  shortreal s;
  integer code;
  initial begin
    code = $value$plusargs("BIG=%e", a);
    $display("%b %h", code != 0, $realtobits(a));
    code = $value$plusargs("NEG=%e", a);
    $display("%b %h", code != 0, $realtobits(a));
    code = $value$plusargs("SHORT=%e", s);
    $display("%b %h", code != 0, $shortrealtobits(s));
  end
endmodule
