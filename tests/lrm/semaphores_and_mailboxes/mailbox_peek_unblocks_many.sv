// 15.4.7: peek() leaves the message in the mailbox, so one message unblocks
// every waiting process up to and including the first get().
module top;
  mailbox #(int) m = new;
  int a, b, c, sent = 7;

  initial m.peek(a);
  initial #1 m.peek(b);
  initial #2 m.get(c);

  initial begin
    #3 m.put(sent);
    #1 $display("peek: %0d", a);
    $display("peek: %0d", b);
    $display("get: %0d", c);
    $display("num: %0d", m.num());
  end
endmodule
