// 15.4.3, 15.5.5, 15.5.5.1: a message of type event is a handle. The retrieved
// event shares the synchronization queue of the original, so a trigger through
// it wakes a process that waits on the original.
module top;
  mailbox #(event) typed = new;
  event e1;
  event got1;
  int woke1 = -1;

  initial begin
    @e1;
    woke1 = $time;
  end

  initial begin
    #1 typed.put(e1);
    typed.get(got1);
    #1 -> got1;
    #1 $display("mailbox #(event), woke at %0d", woke1);
  end
endmodule
