// %e, %f and %g of real and shortreal values, with the default precision of C.
module top;
  real r = 1.5;
  real big = 12345.678;
  shortreal sr = 1.25;
  initial begin
    $display("%f %F", r, r);
    $display("%f", -2.5);
    $display("%f", sr);
    $display("%e", big);
    $display("%g %G", 0.5, 0.5);
    $display("%g", 1.5e10);
  end
endmodule
