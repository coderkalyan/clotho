// The index method is not allowed on an associative array with a wildcard index (7.12.4).
module top;
  int aa[*];
  int n;
  initial begin
    aa[4] = 7;
    aa[5] = 8;
    n = aa.sum(x) with (x.index);
    $display("sum %0d", n);
  end
endmodule
