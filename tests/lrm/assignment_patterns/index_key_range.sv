// 10.9.1: an index key is the declared index of the element, not its position.
module top;
  int a [5:3];
  initial begin
    a = '{5:1, 3:2, default:9};
    $display("a[5]=%0d a[4]=%0d a[3]=%0d", a[5], a[4], a[3]);
  end
endmodule
