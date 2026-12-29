// Ruling on 6.24.3 and 11.4.14.4: a queue of structs with a queue inside gets one element, not one for every 32 bits.
module top;
  typedef struct {
    int h;
    byte p [$];
  } item_t;
  item_t q [$];
  initial begin
    {>>{q}} = 64'h0102030405060708;
    $write("%0d: h %h p %0d:", q.size(), q[0].h, q[0].p.size());
    for (int i = 0; i < q[0].p.size(); i++) $write(" %h", q[0].p[i]);
    $write("\n");
  end
endmodule
