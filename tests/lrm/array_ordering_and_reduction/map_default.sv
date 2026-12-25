// 7.12.5, 7.8.6: map() replaces elements; a default value is none, so the result has no default.
module top;
  int a[int] = '{1: 5, default: 7};
  int y;
  initial begin
    y = a.map() with (item)[1];
    $display("[1] %0d", y);
    y = a.map() with (item)[9];
    $display("[9] %0d", y);
  end
endmodule
