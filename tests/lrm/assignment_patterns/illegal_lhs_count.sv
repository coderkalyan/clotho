// 10.9.1: a pattern on the left shall match the array element for element; v[2] has no target.
module top;
  int v [3] = '{1, 2, 3};
  int a, b;
  initial begin
    '{a, b} = v;
    $display("%0d %0d", a, b);
  end
endmodule
