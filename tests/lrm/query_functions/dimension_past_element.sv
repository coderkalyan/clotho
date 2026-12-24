// 20.7: an array of bit or real has no dimension for the element, so asking for
// one gives x.
module top;
  bit  b[3];
  real c[3];
  initial begin
    $display("bit, 2: %0d", $size(b, 2));
    $display("real, 2: %0d", $size(c, 2));
  end
endmodule
