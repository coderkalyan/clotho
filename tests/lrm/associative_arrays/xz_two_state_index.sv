// 7.8.4, 7.8.6: x in the index expression makes the index invalid, even where the
// cast to a 2-state or narrower index type would remove it.
module top;
  int a[int];
  int b[byte];
  integer k;
  logic [63:0] high;
  initial begin
    a[0] = 10;
    a[9] = 19;
    b[0] = 20;
    k = 'x;
    high = {32'hx, 32'd0};
    $display("read all x %0d", a[k]);
    $display("read dropped x, int %0d", a[high]);
    $display("read dropped x, byte %0d", b[high]);
    $display("read literal %0d", a[4'b1x01]);
    $display("exists %0d %0d %0d %0d", a.exists(k), a.exists(high), b.exists(high),
             a.exists(4'b1x01));
    a[k] = 1;
    a[high] = 2;
    b[high] = 3;
    a[4'b1x01] = 4;
    $display("after writes %0d %0d %0d", a[0], a[9], b[0]);
    a.delete(k);
    a.delete(high);
    b.delete(high);
    a.delete(4'b1x01);
    $display("after deletes %0d %0d", a.num(), b.num());
  end
endmodule
