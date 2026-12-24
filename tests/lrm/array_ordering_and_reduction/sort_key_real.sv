// 7.12.2: the key has the type of the with expression, not that of the element.
module top;
  int q[$] = '{2, 3, 4};
  initial begin
    q.sort() with (1.0 / item);
    $write("q:");
    foreach (q[i]) $write(" %0d", q[i]);
    $display;
  end
endmodule
