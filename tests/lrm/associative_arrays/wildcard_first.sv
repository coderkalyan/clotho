// 7.9.4: first() does not accept a wildcard array.
module top;
  int a[*], b[int];
  int ix, n;
  initial begin
    a[1] = 1;
    b[1] = 1;
    foreach (b[i]) n++;
    void'(a.first(ix));
    void'(b.next(ix));
    $display("%0d %0d", n, ix);
  end
endmodule
