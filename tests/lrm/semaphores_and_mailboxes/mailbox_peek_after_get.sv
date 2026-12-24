// 15.4.5, 15.4.7: get() and peek() wait in one queue. A get() that arrived
// first removes the message, and the peek() behind it waits for the next.
module top;
  mailbox #(int) m = new;
  int got, peeked;

  initial #1 m.get(got);
  initial #2 m.peek(peeked);

  initial begin
    #3 m.put(int'(10));
    #1 $display("get: %0d, peek: %0d", got, peeked);
    m.put(int'(20));
    #1 $display("get: %0d, peek: %0d", got, peeked);
    $display("num: %0d", m.num());
  end
endmodule
