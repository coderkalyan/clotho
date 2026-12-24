// 15.4.9, 8.25: mailboxes of different message types are different class types.
module top;
  mailbox #(int) m1;
  mailbox #(string) m2;

  initial begin
    m2 = new;
    m1 = m2;
    $display("num: %0d", m2.num());
  end
endmodule
