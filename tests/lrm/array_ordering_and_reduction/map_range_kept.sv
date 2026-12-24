// 7.12.5: the result has the range of the source array, here [5:3].
module top;
  int a[5:3] = '{1, 2, 3};
  int y;
  initial begin
    y = a.map() with (item + item)[5];
    $display("[5] %0d", y);
    y = a.map() with (item + item)[3];
    $display("[3] %0d", y);
  end
endmodule
