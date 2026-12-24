// 15.2, 26.7: semaphore and mailbox are names, not keywords. User code can
// redefine them, and std:: still reaches the built-in classes.
module top;
  class semaphore;
    int value = 42;
  endclass

  int mailbox = 7;
  semaphore mine = new;
  std::semaphore keys = new(1);
  std::mailbox #(int) box = new(1);
  int sent = 3;

  initial begin
    $display("user class: %0d", mine.value);
    $display("user variable: %0d", mailbox);
    $display("std::semaphore: %0d", keys.try_get() > 0);
    box.put(sent);
    $display("std::mailbox: %0d", box.num());
  end
endmodule
