// 7.12.5: mapping an associative array gives one with the same index type and index values.
module top;
  int aa[int];
  int r[int];
  initial begin
    aa[-4] = 1;
    aa[70] = 2;
    r[9] = 5;
    r = aa.map() with (int'(item * 10));
    $display("size %0d", r.size());
    $display("%0d %0d", r[-4], r[70]);
  end
endmodule
