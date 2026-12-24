// Table 11-1: legal twin of illegal_modulus_real.
module test;
  int  i, y;
  real r;
  initial begin
    i = 7;
    r = 2.0;
    y = i % int'(r);
    $display("%0d", y);
  end
endmodule
