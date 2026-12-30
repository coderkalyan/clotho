// Ruling on 11.4.14.4: [0 : n-1] with n = 0 is the empty range, not the two elements 0 and -1.
module top;
  int n = 0;
  byte z = 8'hAA;
  byte p [$] = '{8'h11, 8'h22};
  byte q [$];
  initial begin
    q = {>>{p with [0 : n-1], z}};
    $display("pack %0d: %h", q.size(), q[0]);
    {>>{p with [0 : n-1], z}} = 8'hBB;
    $display("unpack %0d: %h %h z %h", p.size(), p[0], p[1], z);
  end
endmodule
