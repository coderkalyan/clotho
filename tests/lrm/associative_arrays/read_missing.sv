// 7.8.6: reading a nonexistent entry warns, returns the Table 7-1 value and
// allocates nothing.
module top;
  int a[int];
  initial begin
    a[1] = 10;
    $display("value %0d", a[2]);
    $display("num %0d", a.num());
  end
endmodule
