// Ruling on 11.4.14.4 with 7.10.5: elements cut from a bounded greedy queue are lost; they do not move to the next item.
module top;
  byte r [$:1];
  byte z;
  initial begin
    {>>{r, z}} = 32'h01020304;
    $write("%0d:", r.size());
    foreach (r[i]) $write(" %h", r[i]);
    $write(" z %h\n", z);
  end
endmodule
