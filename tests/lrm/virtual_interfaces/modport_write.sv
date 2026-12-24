// output and ref members of a modport can be written through a handle, with
// blocking and nonblocking assignments.
interface bus;
  int x = 0;
  int y = 0;
  modport drv (output x, ref y);
endinterface

class agent;
  virtual bus.drv m;
  task later();
    m.x <= 4;
  endtask
endclass

module top;
  bus a();
  bus b();
  agent o;

  initial begin
    o = new;
    o.m = b;
    o.m.x = 1;
    o.m.y = 2;
    o.m.y = o.m.y + 1;
    $display("blocking %0d %0d %0d %0d", a.x, a.y, b.x, b.y);
    o.later();
    #1 $display("nonblocking %0d %0d %0d %0d", a.x, a.y, b.x, b.y);
  end
endmodule
