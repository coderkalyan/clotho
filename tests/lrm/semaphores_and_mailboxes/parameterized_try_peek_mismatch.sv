// 15.4.9: try_peek() with a type mismatch is an error of the compiler, not a negative result.
module top;
  mailbox #(int) m = new;
  int sent = 5, r;
  integer v;

  initial begin
    m.put(sent);
    r = m.try_peek(v);
    $display("num: %0d", m.num());
  end
endmodule
