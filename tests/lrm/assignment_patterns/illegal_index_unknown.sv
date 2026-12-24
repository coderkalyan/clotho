// 10.9.1, 7.4.5: an index key with an x bit is invalid and names no element; it is not index 0.
module top;
  int a [2];
  initial begin
    a = '{1'bx:3, default:1};
    $display("%0d %0d", a[0], a[1]);
  end
endmodule
