// 21.6 with 5.7.1 and 6.12.1: an integer conversion into a real stores the full
// value of the number, whatever its length, and a based number is unsigned.
module plusargs_integer_into_real;
  real a;
  integer code;
  initial begin
    code = $value$plusargs("NUM=%d", a);
    $display("d: %b %f", code != 0, a);
    code = $value$plusargs("NUM=%h", a);
    $display("h: %b %f", code != 0, a);
    code = $value$plusargs("NUM=%o", a);
    $display("o: %b %f", code != 0, a);
    code = $value$plusargs("NUM=%b", a);
    $display("b: %b %f", code != 0, a);
    code = $value$plusargs("NEG=%d", a);
    $display("negative d: %b %f", code != 0, a);
    code = $value$plusargs("ONES=%h", a);
    $display("32 ones: %b %b", code != 0, a == 4294967295.0);
    code = $value$plusargs("LONG=%d", a);
    $display("2**64: %b %b", code != 0, a == 18446744073709551616.0);
  end
endmodule
