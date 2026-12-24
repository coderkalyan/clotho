// 15.4.9: put() of a message that is not assignment compatible with the mailbox type.
module top;
  mailbox #(int) m = new;
  string sent = "text";

  initial begin
    m.put(sent);
    $display("num: %0d", m.num());
  end
endmodule
