// A delayed nonblocking write to an array element by name wakes a process that
// waits on the element through a handle, when the update is made.
interface bus;
  int m[4] = '{0, 0, 0, 0};
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;
  string tw, tv;

  initial forever @(w.m[2]) tw = {tw, $sformatf(" %0d", $time)};
  initial forever @(v.m[2]) tv = {tv, $sformatf(" %0d", $time)};

  initial begin
    #1 b.m[2] <= #1 7;
    #1 a.m[2] <= #1 1;
    #1 a.m[2] <= #1 2;
    #2;
    $display("a%s value %0d", tw, w.m[2]);
    $display("b%s value %0d", tv, v.m[2]);
  end
endmodule
