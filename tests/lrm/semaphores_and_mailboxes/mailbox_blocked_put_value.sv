// 15.4.3: put() takes its message by value when it is called. A change to the
// variable while put() is blocked does not reach the mailbox.
module top;
  mailbox #(int) m = new(1);
  int sent, v;

  initial begin
    sent = 1;
    m.put(sent);
    sent = 2;
    m.put(sent);
  end

  initial begin
    #1 sent = 3;
    #1 m.get(v);
    $display("got %0d", v);
    #1 m.get(v);
    $display("got %0d", v);
  end
endmodule
