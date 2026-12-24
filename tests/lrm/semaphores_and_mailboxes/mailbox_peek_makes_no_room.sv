// 15.4.3, 15.4.7, 15.4.8: peek() and try_peek() remove nothing, so a put()
// blocked on a full mailbox stays blocked.
module top;
  mailbox #(int) m = new(1);
  int r, v;
  bit returned;

  initial begin
    for (int i = 1; i <= 2; i++) m.put(i);
    returned = 1;
  end

  initial begin
    #1 m.peek(v);
    #1 $display("after peek: %0d", returned);
    r = m.try_peek(v);
    #1 $display("after try_peek: %0d", returned);
    m.get(v);
    #1 $display("after get: %0d", returned);
  end
endmodule
