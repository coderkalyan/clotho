// 15.4.6: try_get() removes a message and returns a positive integer. On an
// empty mailbox it returns 0 and, having no message, leaves its argument alone.
module top;
  mailbox #(int) m = new;
  int r, v, sent = 7;

  initial begin
    m.put(sent);
    r = m.try_get(v);
    $display("message: %0d, %0d", r > 0, v);
    $display("num: %0d", m.num());
    v = 9;
    r = m.try_get(v);
    $display("empty: %0d", r);
    $display("argument: %0d", v);
  end
endmodule
