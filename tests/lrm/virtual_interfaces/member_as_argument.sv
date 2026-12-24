// A member reached through a handle can be an output argument of a task or of a
// system function. Writing it that way is a change of the signal.
interface bus;
  int x = 0;
  int changes = 0;
  always @(x) changes++;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;
  int code;

  task automatic give(output int o);
    o = 5;
  endtask

  initial begin
    v = b;
    #1 give(v.x);
    #1 $display("output %0d", b.x);
    code = $sscanf("9", "%d", v.x);
    #1 $display("sscanf %0d", b.x);
    $display("other %0d", a.x);
    $display("changes %0d %0d", a.changes, b.changes);
  end
endmodule
