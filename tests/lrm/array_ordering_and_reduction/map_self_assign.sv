// 7.12.5: the whole result is formed before it replaces the array the expression reads.
module top;
  int a[] = '{1, 2, 3};
  initial begin
    a = a.map(x) with (a[2 - x.index]);
    $write("a:");
    foreach (a[i]) $write(" %0d", a[i]);
    $display;
  end
endmodule
