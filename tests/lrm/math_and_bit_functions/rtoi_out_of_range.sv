// 20.5: $rtoi keeps the low 32 bits of a truncated value that does not fit
// integer, and gives x where there is no integer value.
module top;
  real r, zero;
  initial begin
    r = 3.0e9;
    $display("3e9 %0d", $rtoi(r));
    r = -3.0e9;
    $display("-3e9 %0d", $rtoi(r));
    r = 1.0e10;
    $display("1e10 %0d", $rtoi(r));
    r = 18446744073709559808.0;
    $display("2**64+8192 %0d", $rtoi(r));
    zero = 0.0;
    r = 1.0 / zero;
    $display("infinity %0d", $rtoi(r));
    r = zero / zero;
    $display("not a number %0d", $rtoi(r));
  end
endmodule
