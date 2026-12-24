// 15.4.3: the message of put() has no default, unlike the keyCount of a semaphore.
module top;
  mailbox #(int) m = new;

  initial begin
    m.put();
    $display("num: %0d", m.num());
  end
endmodule
