// In an associative array first and last follow the index order (7.12.1, 7.8.4).
module top;
  int aa[int];
  int r[$];
  initial begin
    aa[5] = 50;
    aa[-7] = 1;
    aa[10] = 60;
    aa[-3] = 40;
    aa[20] = 2;
    aa[7] = 55;
    r = aa.find_first(x) with (x > 9);
    $display("first %0d", r[0]);
    r = aa.find_first_index(x) with (x > 9);
    $display("first_index %0d", r[0]);
    r = aa.find_last(x) with (x > 9);
    $display("last %0d", r[0]);
    r = aa.find_last_index(x) with (x > 9);
    $display("last_index %0d", r[0]);
  end
endmodule
