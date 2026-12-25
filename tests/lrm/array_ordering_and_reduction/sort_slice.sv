// 7.12.2, 7.4.5: sorting a slice reorders those elements inside the array or queue itself,
// from the left bound, and touches no other.
module top;
  int a[7:0] = '{8, 7, 6, 5, 4, 3, 2, 1};
  int q[$] = '{9, 8, 7, 6, 5};
  initial begin
    a[5:3].sort();
    $write("array");
    for (int i = 7; i >= 0; i--) $write(" %0d", a[i]);
    $write("\n");
    q[1:3].sort();
    $write("queue");
    for (int i = 0; i < q.size(); i++) $write(" %0d", q[i]);
    $write("\n");
  end
endmodule
