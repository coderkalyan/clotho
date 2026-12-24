// A delayed nonblocking write by name wakes a process that waits through a handle
// when the update is made. The times of the updates are printed.
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;
  string tw, tv;

  initial forever @(w.x) tw = {tw, $sformatf(" %0d", $time)};
  initial forever @(v.x) tv = {tv, $sformatf(" %0d", $time)};

  initial begin
    #1 b.x <= #1 7;
    #1 a.x <= #1 1;
    #1 a.x <= #1 2;
    #2;
    $display("a%s value %0d", tw, w.x);
    $display("b%s value %0d", tv, v.x);
  end
endmodule
