// 10.10: items that are elements and items that are arrays fill a fixed-size target from its left bound.
module top;
  int A3 [1:3] = '{1, 2, 3};
  int A9 [1:9];
  int down [2:0];
  initial begin
    A9 = {A3, 4, 5, A3, 6};
    foreach (A9[i]) $write(" %0d", A9[i]);
    $write("\n");
    down = {7, 8, 9};
    $display("down[2] %0d down[1] %0d down[0] %0d", down[2], down[1], down[0]);
  end
endmodule
