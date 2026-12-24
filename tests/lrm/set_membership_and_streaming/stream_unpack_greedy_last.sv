// 11.4.14.4: a dynamic array that is the last target takes all the bits that are left.
module top;
  byte h;
  byte d [];
  initial begin
    {>>{h, d}} = 32'h11223344;
    $display("header %h", h);
    $display("array %0d", d.size());
    foreach (d[i]) $display("  %h", d[i]);
  end
endmodule
