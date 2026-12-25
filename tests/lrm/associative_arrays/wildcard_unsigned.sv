// 7.8.1: a signed index expression is treated as unsigned at its own size.
module top;
  int a[*];
  byte b;
  int i;
  initial begin
    b = -1;
    a[b] = 7;
    $display("byte: 8 bits %0d, 32 bits %0d", a.exists(255), a.exists(32'hFFFF_FFFF));
    i = -1;
    a[i] = 8;
    $display("int: 32 bits %0d, 64 bits %0d", a.exists(32'hFFFF_FFFF),
             a.exists(64'hFFFF_FFFF_FFFF_FFFF));
    $display("num %0d", a.num());
  end
endmodule
