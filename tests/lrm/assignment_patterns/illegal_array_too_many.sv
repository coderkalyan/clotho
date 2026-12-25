// 10.9.1: the expressions shall match element for element; the third has no element.
module top;
  int a [2];
  initial begin
    a = '{1, 2, 3};
    $display("%0d %0d", a[0], a[1]);
  end
endmodule
