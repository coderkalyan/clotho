// 9.4.2, 9.4.3, 9.7: @ and wait on a method that returns the status() of a process its
// object holds follow the status, although no member of the object is assigned.
class holder;
  process p;

  function process::state current();
    return p.status();
  endfunction
endclass

module t;
  holder h = new;
  process::state s;

  initial begin
    h.p = process::self();
    #10;
  end

  initial begin
    #1;
    @(h.current());
    s = h.current();
    $display("event at %0d: %s", $time, s.name());
    @(h.current());
    s = h.current();
    $display("event at %0d: %s", $time, s.name());
    wait (h.current() == process::FINISHED);
    $display("wait ended at %0d", $time);
  end

  initial begin
    #3 h.p.suspend();
    #1 h.p.resume();
  end
endmodule
