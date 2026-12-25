// 7.12.5, 10.10: an unpacked array concatenation converts each element of the result to int.
module top;
  int a[] = '{1, 2, 3};
  initial begin
    a = {a.map() with (item + 1'b1)};
    $display("%0d %0d %0d", a[0], a[1], a[2]);
  end
endmodule
