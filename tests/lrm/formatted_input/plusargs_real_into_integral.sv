// 21.6 with 6.12.1: a real number stored in an integral variable is rounded, halves
// away from zero. A negative value is sign-extended, not zero-padded, and a value
// that does not fit is truncated to the low bits.
module plusargs_real_into_integral;
  integer i;
  logic [95:0] w;
  logic [7:0] v;
  integer code;
  initial begin
    code = $value$plusargs("HALF=%f", i);
    $display("%b %0d", code != 0, i);
    code = $value$plusargs("NEG=%f", w);
    $display("%b %h", code != 0, w);
    code = $value$plusargs("BIG=%f", v);
    $display("%b %h", code != 0, v);
  end
endmodule
