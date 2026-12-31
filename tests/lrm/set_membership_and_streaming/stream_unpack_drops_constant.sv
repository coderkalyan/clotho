// Ruling on 8.19 and 11.4.14.3: an unpack may not reach a constant property. An object that only an element refers to that
// the unpack removes from its queue is not reached.
module top;
  class C;
    const byte id = 3;
  endclass
  typedef struct {
    C h;
    byte b;
  } element_t;
  element_t q [$];
  byte t;
  initial begin
    q = '{'{null, 0}, '{null, 0}};
    q[1].h = new;
    {>>{q}} = 8'h05;
    $display("%0d %0d", q.size(), q[0].b);
    q = '{'{null, 0}};
    q[0].h = new;
    {>>{q, t}} = 8'h06;
    $display("%0d %0d", q.size(), t);
  end
endmodule
