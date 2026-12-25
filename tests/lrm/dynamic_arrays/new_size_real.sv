// 7.5.1, 6.12.1: a real size is converted to longint by rounding, with a half away from
// zero. That the operand is converted as by assignment is ruling D5.
module test;
  int d[];
  real r;
  initial begin
    r = 2.5;
    d = new[r];
    $display("%0d", d.size());
    r = 3.2;
    d = new[r];
    $display("%0d", d.size());
  end
endmodule
