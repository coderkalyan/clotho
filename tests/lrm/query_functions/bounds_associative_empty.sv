// 20.7: without elements, $low and $high of an associative dimension are x.
module top;
  int a[byte];
  initial begin
    $display("left %0d right %0d", $left(a), $right(a));
    $display("low %0d high %0d", $low(a), $high(a));
    $display("increment %0d size %0d", $increment(a), $size(a));
  end
endmodule
