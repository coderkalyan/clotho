// 20.7: the first argument may be any expression, sized on its own.
module top;
  logic [7:0]  a;
  logic [15:0] w;
  int          m[4];
  initial begin
    $display("a+w: %0d, size %0d", $dimensions(a + w), $size(a + w));
    $display("concatenation: size %0d", $size({a, w}));
    $display("part-select: size %0d", $size(w[9:4]));
    $display("unpacked slice: %0d, size %0d", $dimensions(m[1:2]), $size(m[1:2]));
    $display("literal: left %0d right %0d", $left(8'h5), $right(8'h5));
  end
endmodule
