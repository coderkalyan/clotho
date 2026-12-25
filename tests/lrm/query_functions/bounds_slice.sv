// 20.7: an unpacked slice has the range [0:n-1], not the indices of its array.
module top;
  int a[0:9];
  int b[9:0];
  initial begin
    $display("ascending: %0d %0d", $left(a[2:5]), $right(a[2:5]));
    $display("descending: %0d %0d", $left(b[5:2]), $right(b[5:2]));
  end
endmodule
