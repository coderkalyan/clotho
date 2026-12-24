// 20.7: an int element brings a packed dimension of its own; a bit or a real
// element does not.
module top;
  int  a[3];
  bit  b[3];
  real c[3];
  initial begin
    $display("int %0d %0d", $dimensions(a), $unpacked_dimensions(a));
    $display("bit %0d %0d", $dimensions(b), $unpacked_dimensions(b));
    $display("real %0d %0d", $dimensions(c), $unpacked_dimensions(c));
    $display("int, 2: %0d", $size(a, 2));
    $display("real, 1: %0d", $size(c, 1));
  end
endmodule
