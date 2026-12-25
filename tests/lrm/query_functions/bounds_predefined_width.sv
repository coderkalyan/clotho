// 20.7: an integer type with a predefined width is a packed array [n-1:0].
`define SHOW(name, x) \
  $display("%s: left %0d right %0d low %0d high %0d increment %0d size %0d", \
           name, $left(x), $right(x), $low(x), $high(x), $increment(x), $size(x))
module top;
  byte     a;
  shortint b;
  int      c;
  longint  d;
  integer  e;
  time     f;
  initial begin
    `SHOW("byte", a);
    `SHOW("shortint", b);
    `SHOW("int", c);
    `SHOW("longint", d);
    `SHOW("integer", e);
    `SHOW("time", f);
  end
endmodule
