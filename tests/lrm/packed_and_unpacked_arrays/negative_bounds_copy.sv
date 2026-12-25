// 7.6, 7.4.6, 11.4.5: whole arrays with negative bounds are copied from left to right, also
// into an array of the other direction, and compared element by element.
module top;
  int from_zero [0:2] = '{1, 2, 3};
  int up [-1:1], other [-1:1], down [1:-1];
  initial begin
    up = from_zero;
    down = up;
    $display("up %0d %0d %0d", up[-1], up[0], up[1]);
    $display("down %0d %0d %0d", down[1], down[0], down[-1]);
    other = up;
    $display("same %b %b", up == other, up != other);
    other[1] = 99;
    $display("last differs %b %b", up == other, up != other);
  end
endmodule
