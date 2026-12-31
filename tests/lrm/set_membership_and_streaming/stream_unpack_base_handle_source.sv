// Ruling on 11.4.14.3 and 6.24.3: a source that is a handle, or holds one, and no stream gives the members of the class
// of the handle. A stream of the handle gives those of the object (11.4.14.1).
module top;
  class Base;
    byte a = 1;
  endclass

  class Derived extends Base;
    byte b = 2;
  endclass

  typedef struct {
    byte x;
    Base h;
  } holder_t;

  Derived d = new;
  Base h = d;
  holder_t s;
  byte q [$];

  initial begin
    {>>{q}} = h;
    $display("%0d", q.size());
    {>>{q}} = {>>{h}};
    $display("%0d", q.size());
    s.x = 8'h07;
    s.h = h;
    {>>{q}} = s;
    $display("%0d", q.size());
  end
endmodule
