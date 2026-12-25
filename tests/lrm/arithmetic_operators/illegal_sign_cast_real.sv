// 6.24.1: the expression in a sign cast shall be integral.
module test;
  real r;
  int  y;
  initial begin
    r = 5.0;
    y = signed'(r);
    $display("%0d", y);
  end
endmodule
