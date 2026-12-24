// 20.8.2, Table 20-4: $atan2(y,x) takes y first and uses both signs to find
// the quadrant.
module top;
  real x, y;
  initial begin
    y = 1.0;
    x = 2.0;
    $display("y=1 x=2 %0.6f", $atan2(y, x));
    x = -1.0;
    $display("y=1 x=-1 %0.6f", $atan2(y, x));
    y = -1.0;
    $display("y=-1 x=-1 %0.6f", $atan2(y, x));
  end
endmodule
