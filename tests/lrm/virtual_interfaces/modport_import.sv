// Subroutines imported by a modport can be called through the handle.
interface bus;
  int x = 0;

  task set(int k);
    x = k;
  endtask

  function int get();
    return x;
  endfunction

  modport host (import set, get);
endinterface

module top;
  bus a();
  bus b();
  virtual bus.host m;

  initial begin
    m = b;
    m.set(4);
    $display("%0d", m.get());
    m = a;
    $display("%0d", m.get());
  end
endmodule
