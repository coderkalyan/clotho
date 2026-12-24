// 15.4.3, 15.4.5: messages are handed out oldest first, to the waiting
// processes in the order in which they arrived, which here is not the order in
// which they appear.
module top;
  mailbox #(int) m = new;
  int third, first, second;

  initial #3 m.get(third);
  initial #1 m.get(first);
  initial #2 m.get(second);

  initial begin
    #4;
    for (int i = 1; i <= 3; i++) m.put(i);
    #1 $display("first to arrive: %0d", first);
    $display("second to arrive: %0d", second);
    $display("third to arrive: %0d", third);
  end
endmodule
