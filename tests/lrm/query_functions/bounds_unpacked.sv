// 20.7: the bounds of a fixed-size unpacked dimension.
`define SHOW(name, x) \
  $display("%s: left %0d right %0d low %0d high %0d increment %0d size %0d", \
           name, $left(x), $right(x), $low(x), $high(x), $increment(x), $size(x))
module top;
  int a[5:2];
  int b[2:5];
  int c[-3:1];
  int d[4];
  int e[7:7];
  initial begin
    `SHOW("descending", a);
    `SHOW("ascending", b);
    `SHOW("negative", c);
    `SHOW("size only", d);
    `SHOW("one element", e);
  end
endmodule
