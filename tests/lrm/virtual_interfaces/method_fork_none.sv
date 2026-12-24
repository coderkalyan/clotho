// Processes that outlive the interface task stay in the instance it was called in.
// The handles are exchanged before the processes start (9.3.2).
interface bus;
  int x = 0;
  int n = 0;

  function void bump(int k);
    n += k;
  endfunction

  task automatic later(int k);
    fork
      #3 x = k;
      #3 bump(k);
    join_none
  endtask
endinterface

module top;
  bus a();
  bus b();
  virtual bus w, v;

  initial begin
    w = a;
    v = b;
    w.later(3);
    v.later(4);
    w = b;
    v = a;
    $display("returned at %0d: %0d %0d", $time, a.x, b.x);
    #4;
    $display("write %0d %0d", a.x, b.x);
    $display("call %0d %0d", a.n, b.n);
  end
endmodule
