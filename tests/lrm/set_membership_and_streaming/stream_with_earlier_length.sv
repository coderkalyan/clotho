// 11.4.14.4: a with range sees the values that the same unpack has already written to its left.
module top;
  byte n1, n2, trailer;
  byte d1 [], d2 [];
  initial begin
    {>>{n1, d1 with [0 +: n1], n2, d2 with [0 +: n2], trailer}} = 48'h02A1A201B1FF;
    $display("first %0d", d1.size());
    foreach (d1[i]) $display("  %h", d1[i]);
    $display("second %0d", d2.size());
    foreach (d2[i]) $display("  %h", d2[i]);
    $display("trailer %h", trailer);
  end
endmodule
