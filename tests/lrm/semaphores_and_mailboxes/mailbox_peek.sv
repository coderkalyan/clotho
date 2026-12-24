// 15.4.7, 15.4.8: peek() and try_peek() copy the oldest message and leave it
// in the mailbox. try_peek() returns 0 when there is none.
module top;
  mailbox #(int) m = new;
  int r, v;

  initial begin
    v = 9;
    r = m.try_peek(v);
    $display("empty try_peek: %0d", r);
    $display("argument: %0d", v);
    for (int i = 1; i <= 2; i++) m.put(i);
    m.peek(v);
    $display("peek: %0d", v);
    v = 0;
    m.peek(v);
    $display("peek again: %0d", v);
    v = 0;
    r = m.try_peek(v);
    $display("try_peek: %0d, %0d", r > 0, v);
    $display("num: %0d", m.num());
    m.get(v);
    $display("get: %0d", v);
    m.get(v);
    $display("get: %0d", v);
  end
endmodule
