// Ruling on 11.4.14.4: an unpack with a range of no elements takes no bits and leaves the array as it is.
module top;
  byte n, z;
  byte p [$];
  byte r [$] = '{8'h55};
  initial begin
    {>>{n, p with [0 +: n], z}} = 16'h00AA;
    $display("empty queue %0d z %h", p.size(), z);
    {>>{n, r with [0 +: n], z}} = 16'h00BB;
    $display("filled queue %0d: %h z %h", r.size(), r[0], z);
  end
endmodule
