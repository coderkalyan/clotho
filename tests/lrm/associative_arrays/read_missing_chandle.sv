// 7.8.6, Table 7-1: a nonexistent chandle entry reads as null, and reading it allocates
// nothing.
module top;
  chandle a[int];
  initial begin
    $display("is null %0d", a[5] == null);
    $display("num %0d", a.num());
  end
endmodule
