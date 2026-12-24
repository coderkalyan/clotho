// 7.8.6: reading with an x or z index returns the user-specified default, silently.
module top;
  typedef logic [3:0] nib_t;
  int a[nib_t] = '{default: -1};
  nib_t k;
  initial begin
    a[0] = 10;
    a[2] = 20;
    k = 4'b00x0;
    $display("x %0d", a[k]);
    k = 4'b00z0;
    $display("z %0d", a[k]);
    $display("num %0d", a.num());
  end
endmodule
