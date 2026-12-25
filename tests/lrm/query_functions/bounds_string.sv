// 20.7, 6.16: a string answers like a dynamic array of bytes.
module top;
  string s;
  initial begin
    $display("empty: left %0d right %0d low %0d high %0d increment %0d size %0d",
             $left(s), $right(s), $low(s), $high(s), $increment(s), $size(s));
    s = "abc";
    $display("abc: left %0d right %0d low %0d high %0d increment %0d size %0d",
             $left(s), $right(s), $low(s), $high(s), $increment(s), $size(s));
  end
endmodule
