// 11.7: legal twin of illegal_signed_function_real.
module test;
  real r;
  int  y;
  initial begin
    r = 5.0;
    y = $signed(int'(r));
    $display("%0d", y);
  end
endmodule
