// 6.12.1: a real expression assigned to an int is evaluated in real, then
// rounded; rounding the operands first would give 2.
module top;
  real r;
  int  i;
  initial begin
    r = 1.25;
    i = r + r;
    $display("%0d", i);
  end
endmodule
