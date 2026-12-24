// 26.7, 26.3: std is wildcard imported into $unit, so a declaration there takes precedence.
class semaphore;
  function int try_get(int n = 1);
    return 42;
  endfunction
endclass

module top;
  semaphore mine = new;
  initial $display("user %0d", mine.try_get());
endmodule
