// 7.12.4, 7.12.5, 7.4.5: the elements of a slice keep their indices, and so does its map().
module top;
  int a[7:0] = '{70, 60, 50, 40, 30, 20, 10, 0};
  int y;
  initial begin
    y = a[5:3].sum() with (item.index);
    $display("index %0d", y);
    y = a[5:3].map() with (item + item)[4];
    $display("map [4] %0d", y);
  end
endmodule
