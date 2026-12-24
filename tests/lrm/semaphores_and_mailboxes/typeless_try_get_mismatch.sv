// 15.4.6, 15.4.8, 6.22.2: try_get() and try_peek() return a negative integer for a
// variable of a type not equivalent to that of the message, and leave variable
// and message alone. Types that differ in signedness, in state or in width are
// not equivalent.
module top;
  mailbox m = new;
  int sent = 5, v;
  int unsigned u = 9;
  integer four_state;
  integer peeked = 9;
  shortint narrow;
  int r;

  initial begin
    m.put(sent);
    r = m.try_get(u);
    $display("try_get, int unsigned: %0d", r < 0);
    $display("argument: %0d", u);
    r = m.try_get(four_state);
    $display("try_get, integer: %0d", r < 0);
    r = m.try_get(narrow);
    $display("try_get, shortint: %0d", r < 0);
    r = m.try_peek(peeked);
    $display("try_peek, integer: %0d", r < 0);
    $display("argument: %0d", peeked);
    $display("num: %0d", m.num());
    r = m.try_get(v);
    $display("try_get, int: %0d, %0d", r > 0, v);
  end
endmodule
