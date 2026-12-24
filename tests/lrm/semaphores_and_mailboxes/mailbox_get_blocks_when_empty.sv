// 15.4.5: get() blocks while the mailbox is empty, returns in the time step in
// which a message is placed, and removes the message.
module top;
  mailbox #(int) m = new;
  int v, sent = 7;
  int returned_at = -1;

  initial begin
    m.get(v);
    returned_at = $time;
  end

  initial begin
    #5 $display("returned at %0d", returned_at);
    m.put(sent);
    #5 $display("returned at %0d with %0d", returned_at, v);
    $display("num: %0d", m.num());
  end
endmodule
