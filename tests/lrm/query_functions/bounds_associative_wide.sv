// 20.7, 10.7: a bound that does not fit in an integer keeps its low 32 bits.
module top;
  int a[int unsigned];
  initial begin
    a[32'h0000_0005] = 1;
    a[32'hf000_0000] = 1;
    $display("right %0d", $right(a));
    $display("low %0d high %0d", $low(a), $high(a));
  end
endmodule
