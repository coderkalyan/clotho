// Ruling on 11.4.14.4: an item with a with has the size of its range on either side of the greedy item.
module top;
  byte a [$], b [$], c [$], d [$];
  int n = 1;
  function automatic void show(string name, byte v [$]);
    $write("%s %0d:", name, v.size());
    foreach (v[i]) $write(" %h", v[i]);
    $write("\n");
  endfunction
  initial begin
    {>>{a with [0 +: n], b}} = 32'h01020304;
    show("range before: range", a);
    show("range before: greedy", b);
    {>>{d, c with [0 +: n]}} = 32'h01020304;
    show("range after: greedy", d);
    show("range after: range", c);
  end
endmodule
