// 7.8.1, 7.9.4: legal counterpart of wildcard_foreach and wildcard_first.
module top;
  int a[*], b[int];
  int ix, n;
  initial begin
    a[1] = 1;
    b[1] = 1;
    foreach (b[i]) n++;
    void'(b.first(ix));
    void'(b.next(ix));
    $display("%0d %0d", n, ix);
  end
endmodule
