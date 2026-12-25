// A slice of a fixed-size array keeps the indices of the array (7.12.1, 7.12.4, 7.4.5).
module top;
  int a[7:0] = '{10, 11, 12, 13, 14, 15, 16, 17};
  int n = 3;
  int r[$];
  initial begin
    r = a[5:3].find_index(x) with (x == 13);
    $display("[5:3] find_index: size %0d index %0d", r.size(), r[0]);
    r = a[n +: 3].find_index(x) with (x == 13);
    $display("[n +: 3] find_index: size %0d index %0d", r.size(), r[0]);
    r = a[5:3].find(x) with (x.index == 5);
    $display("[5:3] index 5: size %0d value %0d", r.size(), r[0]);
  end
endmodule
