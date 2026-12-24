// 15.4.4: try_put() is a function, so a function may call it.
module top;
  mailbox #(int) m = new;
  int sent = 7;

  function void send();
    void'(m.try_put(sent));
  endfunction

  initial begin
    send();
    $display("num: %0d", m.num());
  end
endmodule
