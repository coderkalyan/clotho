// 11.4.3, Table 11-4: zero to a negative power is entirely x, for 2-state
// operands too (11.3.4).
module test;
  logic signed [7:0] zero = 8'sd0, m1 = -8'sd1;
  int izero = 0, im1 = -1;
  integer r;
  initial begin
    $display("logic: %b", zero ** m1);
    r = izero ** im1;
    $display("int: %h", r);
  end
endmodule
