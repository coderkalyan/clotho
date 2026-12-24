// 15.4.5, 15.4.6, 6.22.2: a mailbox keeps the data type of the message, which
// for a handle is its declared class, not the class of the object. A base class
// and a class derived from it are not equivalent.
module top;
  class base;
  endclass

  class derived extends base;
  endclass

  mailbox m = new;
  base b;
  derived d, d2;
  int r;

  initial begin
    d = new;
    m.put(d);
    r = m.try_get(b);
    $display("derived to base: %0d", r < 0);
    r = m.try_get(d2);
    $display("derived to derived: %0d", r > 0);

    b = d;
    m.put(b);
    r = m.try_get(d2);
    $display("base to derived: %0d", r < 0);
    r = m.try_get(b);
    $display("base to base: %0d", r > 0);
  end
endmodule
