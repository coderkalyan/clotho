// 7.8.7, 15.4.6: try_get() takes its message by reference, so a nonexistent element
// given there is allocated even if the mailbox is empty.
module top;
  mailbox #(int) mb = new;
  int b[int];
  int status;
  initial begin
    status = mb.try_get(b[7]);
    $display("empty %0d exists %0d", status, b.exists(7));
    mb.put(3);
    status = mb.try_get(b[8]);
    $display("message %0d value %0d", status > 0, b[8]);
  end
endmodule
