// 6.12.1: the nearest integer is exact: adding 0.5 and truncating goes wrong for
// the largest double below 0.5 and for odd integers above 2**52.
module top;
  real    r;
  int     i;
  longint l;
  initial begin
    r = 0.49999999999999994;
    i = r;
    $display("below one half %0d", i);
    r = -0.49999999999999994;
    i = r;
    $display("above minus one half %0d", i);
    r = 4503599627370497.0;
    l = r;
    $display("odd integer %0d", l);
  end
endmodule
