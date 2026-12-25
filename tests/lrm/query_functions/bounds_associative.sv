// 20.7: an associative dimension. $left and $right come from the index type,
// $low, $high and $size from the allocated elements.
`define SHOW(name, x) \
  $display("%s: left %0d right %0d low %0d high %0d increment %0d size %0d", \
           name, $left(x), $right(x), $low(x), $high(x), $increment(x), $size(x))
module top;
  typedef bit signed [4:1] nibble_t;
  int a[byte];
  int b[bit [3:0]];
  int c[nibble_t];
  int d[int];
  initial begin
    a[3] = 1;
    a[-5] = 1;
    a[40] = 1;
    b[9] = 1;
    b[2] = 1;
    c[1] = 1;
    d[100] = 1;
    `SHOW("byte", a);
    `SHOW("bit [3:0]", b);
    `SHOW("bit signed [4:1]", c);
    `SHOW("int", d);
    a.delete(40);
    `SHOW("byte, one deleted", a);
  end
endmodule
