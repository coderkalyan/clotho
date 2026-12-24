// 11.4.14.4: a with range sees the previous value of a variable unpacked to its right.
module top;
  byte n = 2;
  byte d [];
  initial begin
    {>>{d with [0 +: n], n}} = 24'hAABB01;
    $display("size %0d", d.size());
    foreach (d[i]) $display("  %h", d[i]);
    $display("n %0d", n);
  end
endmodule
