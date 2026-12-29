// 11.4.14.2: 80 bits of a queue in blocks of 12, which cross its bytes and leave a short block of 8, and back.
module top;
  byte q [$] = '{8'h01, 8'h23, 8'h45, 8'h67, 8'h89, 8'hAB, 8'hCD, 8'hEF, 8'h01, 8'h23};
  byte r [$], back [$];
  initial begin
    r = {<<12{q}};
    $write("packed %0d:", r.size());
    foreach (r[i]) $write(" %h", r[i]);
    $write("\n");
    {<<12{back}} = r;
    $write("unpacked %0d:", back.size());
    foreach (back[i]) $write(" %h", back[i]);
    $write("\n");
  end
endmodule
