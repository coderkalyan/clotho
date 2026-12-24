// 20.7: a scalar is equivalent to a simple bit vector type, so it has one
// dimension, [0:0].
module top;
  logic a;
  initial begin
    $display("dimensions %0d %0d", $dimensions(a), $unpacked_dimensions(a));
    $display("left %0d right %0d low %0d high %0d increment %0d size %0d",
             $left(a), $right(a), $low(a), $high(a), $increment(a), $size(a));
  end
endmodule
