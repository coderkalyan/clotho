// 11.3.1: a real member of a structure and a real element of an array, selected by
// an integral index, are real operands.
module top;
  struct {
    int  n;
    real v;
  } s;
  real a [0:2];
  int  k;
  initial begin
    s.v = 1.25;
    k = 2;
    a[k] = 2.5;
    $display("%.2f %.2f", s.v + a[k], a[0]);
  end
endmodule
