// 20.7, 7.2.1: a packed struct has one dimension, [n-1:0] over all its bits.
module top;
  struct packed {
    logic [3:0] a;
    bit   [7:0] b;
  } s;
  initial begin
    $display("dimensions %0d unpacked %0d", $dimensions(s), $unpacked_dimensions(s));
    $display("left %0d right %0d", $left(s), $right(s));
    $display("low %0d high %0d", $low(s), $high(s));
    $display("increment %0d size %0d", $increment(s), $size(s));
  end
endmodule
