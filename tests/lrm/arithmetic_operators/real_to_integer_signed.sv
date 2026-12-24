// 11.8.1: a real converted to an integer by type coercion is signed, so a
// negative one fills a wide unsigned vector with sign bits.
module test;
  real v = -2.0;
  logic [71:0] r;
  initial begin
    r = v;
    $display("-2.0 = %h", r);
  end
endmodule
