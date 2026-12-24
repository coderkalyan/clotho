// 15.4.5, G.4: the message of get() is a ref argument, and a part-select cannot be passed by reference.
module top;
  mailbox #(bit [3:0]) m = new;
  bit [3:0] sent = 4'd5;
  bit [7:0] v;

  initial begin
    m.put(sent);
    m.get(v[3:0]);
    $display("num: %0d", m.num());
  end
endmodule
