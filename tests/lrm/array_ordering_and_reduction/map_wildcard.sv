// 7.8.1, 7.12.5: map() hands out no index, so an array with a wildcard index type may be mapped.
module top;
  int aa[*];
  int r[*];
  initial begin
    aa[4] = 1;
    aa[70] = 2;
    r[9] = 5;
    r = aa.map() with (int'(item * 10));
    $display("size %0d", r.size());
    $display("%0d %0d", r[4], r[70]);
  end
endmodule
