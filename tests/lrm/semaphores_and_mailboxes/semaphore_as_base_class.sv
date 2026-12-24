// 15.2, 8.14, 8.15: semaphore can be used as a base class. A derived class can
// hide get() and call the original through super; a handle of the base class
// reaches the original, because get() is not virtual. A derived class without
// a constructor gets the default number of keys (8.7, 15.3.1).
module top;
  class counted_lock extends semaphore;
    int uses;

    function new(int keys);
      super.new(keys);
    endfunction

    task get(int keyCount = 1);
      super.get(keyCount);
      uses++;
    endtask
  endclass

  class plain extends semaphore;
  endclass

  counted_lock lock = new(1);
  semaphore base;
  plain p = new;

  initial begin
    lock.get();
    lock.get();
  end

  initial begin
    #1 $display("second get blocked, uses: %0d", lock.uses);
    base = lock;
    base.put(2);
    #1 $display("second get returned, uses: %0d", lock.uses);
    base.get();
    $display("get through the base class, uses: %0d", lock.uses);
    $display("key left: %0d", lock.try_get() > 0);

    $display("no constructor, key: %0d", p.try_get() > 0);
    p.put();
    $display("no constructor, key after put: %0d", p.try_get() > 0);
  end
endmodule
