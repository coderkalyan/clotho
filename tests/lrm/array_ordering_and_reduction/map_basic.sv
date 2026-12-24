// 7.12.5: map() returns the array of the with values and leaves its own array alone.
module top;
  int a[] = '{1, 2, 3};
  int r[];
  initial begin
    r = a.map() with (int'(item * 10));
    $write("r:");
    foreach (r[i]) $write(" %0d", r[i]);
    $display;
    $write("a:");
    foreach (a[i]) $write(" %0d", a[i]);
    $display;
  end
endmodule
