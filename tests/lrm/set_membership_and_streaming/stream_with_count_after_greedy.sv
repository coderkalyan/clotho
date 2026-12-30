// Ruling on 11.4.14.4: a greedy item leaves room for a later range whose length is read after it, from the same stream.
module top;
  byte b [$], a [$];
  byte n = 0;
  initial begin
    {>>{b, n, a with [0 +: n]}} = 32'h05060107;
    $write("b %0d:", b.size());
    foreach (b[i]) $write(" %h", b[i]);
    $write(" n %h a %0d:", n, a.size());
    foreach (a[i]) $write(" %h", a[i]);
    $write("\n");
  end
endmodule
