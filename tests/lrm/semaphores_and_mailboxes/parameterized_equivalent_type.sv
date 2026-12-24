// 15.4.9: an argument is legal if its type is equivalent to the mailbox type,
// even if it does not match it.
module top;
  mailbox #(int) m = new;
  bit signed [0:31] sent = -5, v;
  int r;

  initial begin
    m.put(sent);
    r = m.try_peek(v);
    $display("try_peek: %0d, %0d", r > 0, v);
    v = 0;
    m.get(v);
    $display("get: %0d", v);
  end
endmodule
