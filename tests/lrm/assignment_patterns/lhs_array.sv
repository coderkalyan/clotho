// 10.9: a pattern on the left takes the elements of the array on the right from left to right.
// The array is read before any member is written, also when the members belong to it (10.4.1).
module top;
  int b [3:0] = '{1, 2, 3, 4};
  int v [2] = '{1, 2};
  int w, x, y, z;
  initial begin
    '{w, x, y, z} = b;
    $display("w=%0d x=%0d y=%0d z=%0d", w, x, y, z);
    '{v[1], v[0]} = v;
    $display("own elements: %0d %0d", v[0], v[1]);
  end
endmodule
