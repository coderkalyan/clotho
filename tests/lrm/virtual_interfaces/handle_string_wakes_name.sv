// A nonblocking write to a string through a handle wakes a process that waits by
// name, also after an ordinary write by name in the same time step. In a, that
// nonblocking write restores the string last written through the handle.
interface bus;
  string s = "";
  string t = "";
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;
  int sa = 0, sb = 0, ta = 0, tb = 0;

  initial forever @(a.s) sa++;
  initial forever @(b.s) sb++;
  initial forever @(a.t) ta++;
  initial forever @(b.t) tb++;

  initial begin
    #1 v.s <= "b1";
    #1 w.s <= "a1";
    #1 w.s <= "a2";
    #1 $display("nonblocking %0d %0d %s %s", sa, sb, a.s, b.s);
    w.t <= "one";
    #1 a.t = "two";
    w.t <= "one";
    b.t = "three";
    v.t <= "four";
    #1 $display("after ordinary %0d %0d %s %s", ta, tb, a.t, b.t);
  end
endmodule
