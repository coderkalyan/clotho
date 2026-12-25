// 20.7, 6.22.2: an enum is not equivalent to a simple bit vector type, so it has
// no dimensions, whatever its base type.
module top;
  enum logic [3:0] {A, B} e;
  initial begin
    $display("dimensions %0d %0d", $dimensions(e), $unpacked_dimensions(e));
    $display("left %0d size %0d", $left(e), $size(e));
  end
endmodule
