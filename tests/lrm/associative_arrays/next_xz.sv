// 7.9.6, 7.9.7: with an x in the argument no index is greater or smaller, so next()
// and prev() return 0 and leave it unchanged.
module top;
  typedef logic [3:0] nib_t;
  int a[nib_t];
  nib_t k;
  int status;
  initial begin
    a[0] = 1;
    a[8] = 2;
    k = 4'b00x1;
    status = a.next(k);
    $display("next %0d index %b", status, k);
    status = a.prev(k);
    $display("prev %0d index %b", status, k);
  end
endmodule
