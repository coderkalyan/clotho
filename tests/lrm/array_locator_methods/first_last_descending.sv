// First is closest to the leftmost index, also when that is the highest (7.12.1).
module top;
  int a[7:4] = '{10, 21, 32, 43};
  int r[$];
  initial begin
    r = a.find_first(x) with (x > 15 && x < 40);
    $display("first %0d", r[0]);
    r = a.find_first_index(x) with (x > 15 && x < 40);
    $display("first_index %0d", r[0]);
    r = a.find_last(x) with (x > 15 && x < 40);
    $display("last %0d", r[0]);
    r = a.find_last_index(x) with (x > 15 && x < 40);
    $display("last_index %0d", r[0]);
  end
endmodule
