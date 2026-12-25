// 26.7: user code may redefine a name of std; std:: still reaches the original.
module top;
  class semaphore;
    function int try_get(int n = 1);
      return 42;
    endfunction
  endclass
  semaphore mine = new;
  std::semaphore theirs = new(1);
  bit first, second;
  initial begin
    first = theirs.try_get() > 0;
    second = theirs.try_get() > 0;
    $display("user %0d", mine.try_get());
    $display("std %b %b", first, second);
  end
endmodule
