// 20.7.1: a variable dimension is allowed on an array with an inner dynamic
// dimension, as long as it selects another one.
module top;
  int a[3][][5];
  int n;
  initial begin
    n = 1;
    $display("1: %0d", $size(a, n));
    n = 3;
    $display("3: %0d", $size(a, n));
  end
endmodule
