// Ruling on 11.4.14.4: if several sizes of the greedy item agree with the length read after it, the largest is used.
// One byte in b agrees with a length of 2, and two bytes agree with a length of 1.
module top;
  byte b [$], a [$];
  byte n = 0;
  initial begin
    {>>{b, n, a with [0 +: n]}} = 32'h05020107;
    $write("b %0d:", b.size());
    foreach (b[i]) $write(" %h", b[i]);
    $write(" n %h a %0d:", n, a.size());
    foreach (a[i]) $write(" %h", a[i]);
    $write("\n");
  end
endmodule
