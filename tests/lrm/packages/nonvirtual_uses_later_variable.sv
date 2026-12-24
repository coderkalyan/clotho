// 26.2, 8.24, 10.5: an initializer reaches a later variable through a non-virtual out-of-block method.
package p;
  class box;
    int value = 7;
  endclass
  class holder;
    extern function int read();
  endclass
  function automatic int start();
    holder h = new;
    return h.read();
  endfunction
  int early = start();
  box later;
  function int holder::read();
    if (later == null) return -1;
    return later.value;
  endfunction
endpackage

module top;
  import p::*;
  initial begin
    $display("early %0d", early);
    later = new;
    $display("set %0d", start());
  end
endmodule
