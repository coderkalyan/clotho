// 7.8.4, 7.9.2, 7.9.3: an index containing x or z names no entry.
module top;
  typedef logic [3:0] nib_t;
  int a[nib_t];
  nib_t k;
  initial begin
    a[0] = 1;
    a[2] = 2;
    k = 4'b00x0;
    $display("x exists %0d", a.exists(k));
    a.delete(k);
    $display("num %0d", a.num());
    k = 4'b00z0;
    $display("z exists %0d", a.exists(k));
  end
endmodule
