// 9.4.2 with 8.11: a property named in a method without a handle is that of the
// object the method was called for, whatever happens to the caller's handle.
class Base;
  protected int on;

  function void set_on(input int value);
    on = value;
  endfunction

  virtual task watch(output int woke);
    woke = -1;
  endtask
endclass

class Derived extends Base;
  Derived h;

  virtual task watch(output int woke);
    @on woke = $time;
  endtask

  task watch_handle(output int woke);
    @h woke = $time;
  endtask
endclass

module top;
  Derived d0 = new;
  Derived d1 = new;
  Base b;
  int first, second, other, handle;

  initial begin
    b = d0;
    b.watch(first);
  end
  initial d0.watch(second);
  initial d1.watch(other);
  initial d0.watch_handle(handle);

  initial begin
    #1 d1.set_on(1);
    #1 b = d1;
    #1 d0.set_on(1);
    #1 d0.h = d1;
    #1 $display("first waiter, handle replaced: %0d", first);
    $display("second waiter on the object: %0d", second);
    $display("waiter on another object: %0d", other);
    $display("waiter on a handle property: %0d", handle);
  end
endmodule
