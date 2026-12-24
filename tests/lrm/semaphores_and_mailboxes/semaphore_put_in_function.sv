// 15.3.2: put() is a void function, so a function may call it.
module top;
  semaphore s = new(1);

  function void use_semaphore();
    s.put();
  endfunction

  initial begin
    use_semaphore();
    $display("two keys: %0d", s.try_get(2) > 0);
  end
endmodule
