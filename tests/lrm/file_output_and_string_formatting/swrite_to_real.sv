// The output variable cannot be real.
module swrite_to_real;
  real r;
  initial $swrite(r, "12");
endmodule
