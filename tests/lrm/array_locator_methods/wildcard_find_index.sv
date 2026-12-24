// Index locators are not allowed on an associative array with a wildcard index (7.12.1, 7.8.1).
module top;
  int aa[*];
  int r[$];
  initial begin
    aa[4] = 7;
    r = aa.find_index(x) with (x == 7);
    $display("size %0d index %0d", r.size(), r[0]);
  end
endmodule
