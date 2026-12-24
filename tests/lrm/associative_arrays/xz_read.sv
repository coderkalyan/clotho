// 7.8.6: reading with an x index warns and returns the nonexistent entry value.
module top;
  typedef logic [3:0] nib_t;
  int a[nib_t];
  nib_t k;
  initial begin
    a[0] = 10;
    a[2] = 20;
    k = 4'b00x0;
    $display("value %0d", a[k]);
    $display("num %0d", a.num());
  end
endmodule
