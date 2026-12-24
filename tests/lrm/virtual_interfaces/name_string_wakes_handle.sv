// A nonblocking write to a string by name wakes a process that waits through a
// handle, also after an ordinary write through the handle in the same time step. In
// a, that nonblocking write restores the string last written by name.
interface bus;
  string s = "";
  string t = "";
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;
  int sw = 0, sv = 0, tw = 0, tv = 0;

  initial forever @(w.s) sw++;
  initial forever @(v.s) sv++;
  initial forever @(w.t) tw++;
  initial forever @(v.t) tv++;

  initial begin
    #1 b.s <= "b1";
    #1 a.s <= "a1";
    #1 a.s <= "a2";
    #1 $display("nonblocking %0d %0d %s %s", sw, sv, w.s, v.s);
    a.t <= "one";
    #1 w.t = "two";
    a.t <= "one";
    v.t = "three";
    b.t <= "four";
    #1 $display("after ordinary %0d %0d %s %s", tw, tv, w.t, v.t);
  end
endmodule
