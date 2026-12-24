// 25.7.4: disabling an extern forkjoin task through a module instance disables
// only the task call to that module; the call still waits for the others.
interface bus;
  extern forkjoin task work();
  modport target (export work);
endinterface

module worker #(parameter int D = 1) (bus.target p);
  bit finished = 0;
  task p.work();
    #D finished = 1;
  endtask
endmodule

module top;
  bus b();
  worker #(10) w1(.p(b));
  worker #(20) w2(.p(b));
  initial begin
    #1 b.work();
    $display("call returned at %0d", $time);
  end
  initial #5 disable w1.p.work;
  initial #30 $display("finished: %b %b", w1.finished, w2.finished);
endmodule
