// 15.4.3, 15.4.9, 15.5.5, 15.5.5.1: a typeless mailbox takes a message of type
// event too. The retrieved event shares the synchronization queue of the
// original, so a trigger through it wakes a process that waits on the original.
module top;
  mailbox typeless = new;
  event e2;
  event got2;
  int woke2 = -1;

  initial begin
    @e2;
    woke2 = $time;
  end

  initial begin
    #1 typeless.put(e2);
    typeless.get(got2);
    #1 -> got2;
    #1 $display("typeless mailbox, woke at %0d", woke2);
  end
endmodule
