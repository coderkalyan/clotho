// 10.9.1, 7.4.5: the index keys of a pattern for a slice are indices of the array. A slice at a
// variable position takes a positional pattern.
module top;
  int a [0:3] = '{4{0}};
  int i = 2;
  initial begin
    a[1:2] = '{2:5, 1:6};
    $display("keyed: %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    a[i +: 2] = '{7, 8};
    $display("variable position: %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
  end
endmodule
