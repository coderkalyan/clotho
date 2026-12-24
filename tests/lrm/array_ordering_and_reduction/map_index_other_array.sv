// 7.12.5: the index pairs each element with that of another array; a queue takes the result.
module top;
  int a[] = '{2, 3, 4};
  int b[] = '{2, 3, 5};
  int c[$];
  initial begin
    c = a.map(x) with (x + b[x.index]);
    $write("c:");
    foreach (c[i]) $write(" %0d", c[i]);
    $display;
  end
endmodule
