// 7.8.5, 7.8.6: an unpacked array index with x in one element is invalid.
module top;
  typedef logic [3:0] pair_t[2];
  int a[pair_t];
  pair_t p;
  initial begin
    p = '{4'd1, 4'd0};
    a[p] = 5;
    p[1] = 4'b000x;
    $display("read %0d", a[p]);
    a[p] = 6;
    $display("num %0d", a.num());
    p[1] = 4'd0;
    $display("value %0d", a[p]);
  end
endmodule
