// 10.9.1: a type key does not set an element already set by index, though it is written later.
module top;
  int a [3];
  initial begin
    a = '{1:7, int:3};
    $display("%0d %0d %0d", a[0], a[1], a[2]);
  end
endmodule
