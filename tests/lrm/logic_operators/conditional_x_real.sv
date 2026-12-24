// 11.4.11, Table 7-1: with an ambiguous condition, a real result is the common
// value of the arms if they are equal and 0.0 otherwise.
module t;
  logic cx = 1'bx;
  real a = 1.5, same = 1.5, b = 2.5;
  int i = 4;
  real r;
  initial begin
    r = cx ? a : same;
    $display("1.5 1.5: %0.1f", r);
    r = cx ? a : b;
    $display("1.5 2.5: %0.1f", r);
    r = cx ? i : b;
    $display("int 4 2.5: %0.1f", r);
  end
endmodule
