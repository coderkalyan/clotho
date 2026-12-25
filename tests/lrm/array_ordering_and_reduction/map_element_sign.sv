// 7.6, 6.22.2: 1'b1 makes the elements unsigned (11.8.1), so they are not equivalent to int.
module top;
  int a[] = '{1, 2, 3};
  initial begin
    a = a.map() with (item + 1'b1);
    $display("%0d %0d %0d", a[0], a[1], a[2]);
  end
endmodule
