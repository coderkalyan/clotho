// 15.3.2, 15.4.2, 15.4.3, 15.4.5, 15.4.7, a ruling: put() gives the key or the
// message to the waiting process at once, and the get() that makes room places
// the message of a waiting put(). The caller sees the result in its next
// statement, whether or not the other process has run.
module top;
  semaphore s = new;
  mailbox #(int) m = new;
  mailbox #(int) p = new;
  mailbox #(int) full = new(1);
  int a, b, c, v;

  initial s.get();
  initial m.get(a);
  initial p.peek(b);
  initial #1 p.get(c);
  initial for (int i = 1; i <= 2; i++) full.put(i);

  initial begin
    #2 s.put();
    $display("get waiting, key left after put: %0d", s.try_get() > 0);
    m.put(int'(7));
    $display("get waiting, num after put: %0d", m.num());
    p.put(int'(7));
    $display("peek and get waiting, num after put: %0d", p.num());
    full.get(v);
    $display("put waiting, num after get: %0d", full.num());
  end
endmodule
