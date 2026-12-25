// 20.7: the bounds of a packed dimension.
`define SHOW(name, x) \
  $display("%s: left %0d right %0d low %0d high %0d increment %0d size %0d", \
           name, $left(x), $right(x), $low(x), $high(x), $increment(x), $size(x))
module top;
  logic [7:4]  a;
  logic [0:7]  b;
  logic [-1:4] c;
  logic [3:3]  d;
  initial begin
    `SHOW("descending", a);
    `SHOW("ascending", b);
    `SHOW("negative", c);
    `SHOW("one bit", d);
  end
endmodule
