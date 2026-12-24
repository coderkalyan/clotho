// 15.4.9: get() into a variable of a type not equivalent to the mailbox type.
module top;
  mailbox #(int) m = new;
  int sent = 5;
  integer v;

  initial begin
    m.put(sent);
    m.get(v);
    $display("num: %0d", m.num());
  end
endmodule
