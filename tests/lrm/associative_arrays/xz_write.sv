// 7.8.6: a write with an x index is ignored, with a warning.
module top;
  typedef logic [3:0] nib_t;
  int a[nib_t];
  nib_t k;
  initial begin
    a[0] = 10;
    a[2] = 20;
    k = 4'b00x0;
    a[k] = 99;
    $display("num %0d", a.num());
    $display("values %0d %0d", a[0], a[2]);
  end
endmodule
