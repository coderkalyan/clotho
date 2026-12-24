// 11.7, a ruling: $signed returns the bits of its argument, and a real has no
// number of bits, so a real argument is illegal.
module test;
  real r;
  int  y;
  initial begin
    r = 5.0;
    y = $signed(r);
    $display("%0d", y);
  end
endmodule
