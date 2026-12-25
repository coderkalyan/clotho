// 15.3.3, 15.3.4: a request for 0 keys succeeds, and takes none, whenever 0 is
// less than or equal to the number of available keys. That number can be
// negative (15.3.1).
module top;
  semaphore one = new(1);
  semaphore zero = new(0);
  semaphore negative = new(-2);
  bit returned;

  initial begin
    zero.get(0);
    returned = 1;
  end

  initial begin
    $display("one key, try_get(0): %0d", one.try_get(0) > 0);
    $display("one key, then try_get(1): %0d", one.try_get(1) > 0);
    $display("no key, try_get(0): %0d", zero.try_get(0) > 0);
    #1 $display("no key, get(0) returned: %0d", returned);
    $display("minus two keys, try_get(0): %0d", negative.try_get(0) > 0);
  end
endmodule
