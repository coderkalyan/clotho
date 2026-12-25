// 7.12.4: index is the element's index as declared: 1*7 + 10*6 + 100*5.
module top;
  int a[7:5] = '{1, 10, 100};
  int y;
  initial begin
    y = a.sum() with (item * item.index);
    $display("y=%0d", y);
  end
endmodule
