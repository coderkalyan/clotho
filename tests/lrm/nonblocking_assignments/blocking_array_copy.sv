// 10.2, 7.6: an array assignment copies the elements; later writes to the source
// do not reach the target.
module top;
  int a [0:2];
  int b [0:2];

  initial begin
    a = '{1, 2, 3};
    b = a;
    a[0] = 9;
    $display("%0d %0d %0d", b[0], b[1], b[2]);
  end
endmodule
