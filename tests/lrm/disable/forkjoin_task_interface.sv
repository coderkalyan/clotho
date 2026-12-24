// Disabling an extern forkjoin task through the interface instance disables the
// calls to all modules that export it (25.7.4).
interface ifc;
  extern forkjoin task work();
  modport tgt (export work);
endinterface

module target #(parameter int D = 1) (ifc.tgt a);
  task a.work();
    #D $display("target %0d finished", D);
  endtask
endmodule

module top;
  ifc i();
  target #(10) m1(i);
  target #(20) m2(i);

  initial begin
    i.work();
    $display("returned at %0d", $time);
  end

  initial
    #5 disable i.work;
endmodule
