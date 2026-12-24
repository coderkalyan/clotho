// 10.9.1: the expressions shall match element for element; a[2] has none.
module top;
  int a [3];
  initial begin
    a = '{1, 2};
    $display("%0d %0d", a[0], a[1]);
  end
endmodule
