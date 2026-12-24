// A member reached through a handle can be passed by reference: the write is seen
// at once in the represented instance, and is a change of the signal.
interface bus;
  int x = 0;
  int changes = 0;
  always @(x) changes++;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  task automatic set(ref int r);
    r = 7;
    #1 $display("inside %0d %0d", a.x, b.x);
  endtask

  initial begin
    v = b;
    #1 set(v.x);
    $display("changes %0d %0d", a.changes, b.changes);
  end
endmodule
