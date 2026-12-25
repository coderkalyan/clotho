// 10.5, 10.10: in an initializer, too, the first item goes to the left bound of the target,
// which is the lowest index here.
module top;
  int a [0:3] = {4, 5, 3, 1};
  initial begin
    $display("%0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    $finish;
  end
endmodule
