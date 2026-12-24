// 20.8.2, Table 20-4: $hypot matches C hypot, which does not overflow when
// only the squares would.
module top;
  real x, y;
  initial begin
    x = 3.0;
    y = 4.0;
    $display("3 4 %0.6f", $hypot(x, y));
    x = 3.0e200;
    y = 4.0e200;
    $display("scaled %0.6f", $hypot(x, y) / 1.0e200);
  end
endmodule
