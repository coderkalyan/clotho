// 10.9.1: an index key gives the value of the element it names; the array has no element 5.
module top;
  int a [2];
  initial begin
    a = '{0:1, 1:2, 5:3};
    $display("%0d %0d", a[0], a[1]);
  end
endmodule
