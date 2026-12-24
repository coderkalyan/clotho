// 9.4.2, 9.4.3, 15.3.4, 15.4.2: num() and try_get() are nonvirtual functions, so
// a wait or an event control can use them, directly or through a method that
// calls them. It responds when the contents of the object change. Spare keys
// are put because the LRM does not fix how often a condition is evaluated.
module top;
  class channel;
    mailbox #(int) box = new;

    function bit ready();
      return box.num() > 0;
    endfunction
  endclass

  class pair extends mailbox #(int);
    function bit two();
      return num() >= 2;
    endfunction
  endclass

  mailbox #(int) m = new;
  semaphore s = new;
  channel ch = new;
  pair pr = new;
  int changed_at = -1, two_at = -1, none_at = -1, key_at = -1;
  int ready_at = -1, pair_at = -1;
  int v;

  initial begin
    @(m.num());
    changed_at = $time;
  end

  initial begin
    wait (m.num() == 2);
    two_at = $time;
    wait (m.num() == 0);
    none_at = $time;
  end

  initial begin
    wait (s.try_get() > 0);
    key_at = $time;
  end

  initial begin
    wait (ch.ready());
    ready_at = $time;
  end

  initial begin
    wait (pr.two());
    pair_at = $time;
  end

  initial begin
    #1 m.put(int'(1));
    #1 m.put(int'(2));
    #1 m.get(v);
    #1 m.get(v);
    #1 s.put(100);
    #1 ch.box.put(int'(1));
    #1 pr.put(int'(1));
    #1 pr.put(int'(2));
    #1 $display("@ num: %0d", changed_at);
    $display("wait for two messages: %0d", two_at);
    $display("wait for none: %0d", none_at);
    $display("wait for a key: %0d", key_at);
    $display("wait on a method that reads a mailbox property: %0d", ready_at);
    $display("wait on a method of a derived class: %0d", pair_at);
  end
endmodule
