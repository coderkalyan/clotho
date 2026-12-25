// 20.7.1: fixed-size dimensions behind a dynamic one can be queried, and so
// can a selected dynamic subarray.
module top;
  int a[3][][5];
  int q[$][5];
  initial begin
    $display("unpacked %0d", $unpacked_dimensions(a));
    a[2] = new[4];
    $display("a, 1: %0d", $size(a, 1));
    $display("a[2], 1: %0d", $size(a[2], 1));
    $display("a[1], 1: %0d", $size(a[1], 1));
    $display("a, 3: %0d", $size(a, 3));
    $display("a, 4: %0d", $size(a, 4));
    $display("empty queue, 2: %0d", $size(q, 2));
  end
endmodule
