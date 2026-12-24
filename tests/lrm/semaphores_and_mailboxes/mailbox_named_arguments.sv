// 15.4.1 to 15.4.8, G.4: the arguments are named bound and message.
module top;
  mailbox #(int) m = new(.bound(1));
  int r, v, sent = 7;

  initial begin
    m.put(.message(sent));
    $display("try_put: %0d", m.try_put(.message(sent)) > 0);
    m.peek(.message(v));
    $display("peek: %0d", v);
    r = m.try_peek(.message(v));
    $display("try_peek: %0d", r > 0);
    m.get(.message(v));
    $display("get: %0d", v);
    r = m.try_get(.message(v));
    $display("try_get: %0d", r > 0);
  end
endmodule
