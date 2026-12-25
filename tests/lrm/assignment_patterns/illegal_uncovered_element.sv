// 10.9.1: every element shall be covered by an index, a type or the default; a[1] is not.
module top;
  int a [3];
  initial begin
    a = '{0:1, 2:3};
    $display("%0d %0d", a[0], a[2]);
  end
endmodule
