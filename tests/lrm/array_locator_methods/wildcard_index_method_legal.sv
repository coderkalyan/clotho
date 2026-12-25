// The legal twin of wildcard_index_method: the expression uses only the element (7.12.4).
module top;
  int aa[*];
  int n;
  initial begin
    aa[4] = 7;
    aa[5] = 8;
    n = aa.sum(x) with (x);
    $display("sum %0d", n);
  end
endmodule
