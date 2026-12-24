// 7.12.5: the with clause of map() is required.
module top;
  int a[] = '{1, 2, 3};
  int r[];
  initial begin
    r = a.map();
    $write("r:");
    foreach (r[i]) $write(" %0d", r[i]);
    $display;
    $write("a:");
    foreach (a[i]) $write(" %0d", a[i]);
    $display;
  end
endmodule
