// unique_index is an index locator too: not allowed with a wildcard index (7.12.1, 7.8.1).
module top;
  int aa[*];
  int r[$];
  initial begin
    aa[4] = 7;
    r = aa.unique_index();
    $display("size %0d index %0d", r.size(), r[0]);
  end
endmodule
