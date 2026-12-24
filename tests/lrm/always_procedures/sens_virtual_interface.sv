// 9.2.2.2.1, 25.9: a virtual interface is a variable, so reading through it puts
// it in the list. That the member read is in the list too is a ruling: 25.9 bars
// members from sensitivity lists, but its own example waits for one.
// 9.2.2.2: the run at time zero does not depend on the operand.
interface ifc;
  logic a = 1;
endinterface

module top;
  ifc i1();
  ifc i2();
  virtual ifc vif = i1;
  logic y;

  always_comb y = vif.a;

  initial begin
    #1 $display("time zero: y=%b", y);
    i1.a = 0;
    #1 $display("member changed: y=%b", y);
    vif = i2;
    #1 $display("vif changed: y=%b", y);
    i2.a = 0;
    #1 $display("member of the new instance changed: y=%b", y);
  end
endmodule
