// A class in the compilation unit, outside every module, can call the
// subroutines of an interface through its handles.
interface bus;
  int x = 0;

  task automatic put(int k);
    #1 x = k;
  endtask

  function int get();
    return x;
  endfunction
endinterface

class env;
  virtual bus h;

  task run(int k);
    h.put(k);
    $display("get %0d", h.get());
  endtask
endclass

module top;
  bus a();
  bus b();
  env e;

  initial begin
    e = new;
    e.h = b;
    e.run(3);
    $display("members %0d %0d", a.x, b.x);
  end
endmodule
