// Ruling on 11.4.14.1 with 8.26: a handle of an interface class is followed to its object, also as an operand.
module top;
  interface class Shape; endclass
  class Square implements Shape; byte a = 8'h22; endclass
  class O; byte x = 8'h11; Shape i; byte y = 8'h33; endclass
  O o;
  Square s;
  byte q [$];
  function void show();
    $write("%0d:", q.size());
    foreach (q[k]) $write(" %h", q[k]);
    $write("\n");
  endfunction
  initial begin
    o = new;
    q = {>>{o}};
    show();
    s = new;
    o.i = s;
    q = {>>{o}};
    show();
    q = {>>{o.i}};
    show();
    {>>{o}} = 24'hAABBCC;
    $display("%h %h %h", o.x, s.a, o.y);
  end
endmodule
