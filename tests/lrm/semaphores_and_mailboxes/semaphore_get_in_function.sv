// 15.3.3: get() is a task, so a function shall not call it, even with a key available.
module top;
  semaphore s = new(1);

  function void use_semaphore();
    s.get();
  endfunction

  initial begin
    use_semaphore();
    $display("two keys: %0d", s.try_get(2) > 0);
  end
endmodule
