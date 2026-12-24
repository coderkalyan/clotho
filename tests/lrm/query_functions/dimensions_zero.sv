// 20.7: any other type has no dimensions, and the other functions give x for it.
module top;
  real r;
  struct {
    int  a;
    byte b[4];
  } s;
  initial begin
    $display("real %0d %0d", $dimensions(r), $unpacked_dimensions(r));
    $display("struct %0d %0d", $dimensions(s), $unpacked_dimensions(s));
    $display("real: left %0d right %0d low %0d", $left(r), $right(r), $low(r));
    $display("real: high %0d increment %0d size %0d", $high(r), $increment(r), $size(r));
    $display("struct: size %0d", $size(s));
  end
endmodule
