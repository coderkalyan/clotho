// 26.2, 26.3, 8.24: an initializer runs a method whose body uses a variable declared after it.
package p;
  class holder;
    extern virtual function int read();
  endclass
  holder first;
  int early = start();
  class box;
    int value = 7;
  endclass
  box later;
  function int holder::read();
    if (later == null) return -1;
    return later.value;
  endfunction
  function automatic int start();
    holder h = new;
    return h.read();
  endfunction
endpackage

module top;
  import p::*;
  initial begin
    $display("early %0d", early);
    first = new;
    $display("null %0d", first.read());
    later = new;
    $display("set %0d", first.read());
  end
endmodule
