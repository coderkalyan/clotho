// 20.7: a constant dimension that the array does not have gives x.
module top;
  logic [7:0] a [3];
  initial begin
    $display("3: left %0d right %0d low %0d", $left(a, 3), $right(a, 3), $low(a, 3));
    $display("3: high %0d increment %0d size %0d", $high(a, 3), $increment(a, 3), $size(a, 3));
    $display("0: size %0d", $size(a, 0));
    $display("-1: size %0d", $size(a, -1));
    $display("2: size %0d", $size(a, 2));
  end
endmodule
