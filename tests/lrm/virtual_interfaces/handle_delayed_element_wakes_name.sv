// A delayed nonblocking write to an array element through a handle wakes a process
// that waits on the element by name, when the update is made.
interface bus;
  int m[4] = '{0, 0, 0, 0};
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;
  string ta, tb;

  initial forever @(a.m[2]) ta = {ta, $sformatf(" %0d", $time)};
  initial forever @(b.m[2]) tb = {tb, $sformatf(" %0d", $time)};

  initial begin
    #1 v.m[2] <= #1 7;
    #1 w.m[2] <= #1 1;
    #1 w.m[2] <= #1 2;
    #2;
    $display("a%s value %0d", ta, a.m[2]);
    $display("b%s value %0d", tb, b.m[2]);
  end
endmodule
