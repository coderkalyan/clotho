// 7.8.1: a wildcard array shall not be used in a foreach loop.
module top;
  int a[*], b[int];
  int ix, n;
  initial begin
    a[1] = 1;
    b[1] = 1;
    foreach (a[i]) n++;
    void'(b.first(ix));
    void'(b.next(ix));
    $display("%0d %0d", n, ix);
  end
endmodule
