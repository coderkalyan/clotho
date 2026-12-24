// 15.4.3: put() is a task, so a function shall not call it, even on an unbounded mailbox.
module top;
  mailbox #(int) m = new;
  int sent = 7;

  function void send();
    m.put(sent);
  endfunction

  initial begin
    send();
    $display("num: %0d", m.num());
  end
endmodule
