// 25.7.4: the tasks of an extern forkjoin call run concurrently, and the call
// returns when the last of them has finished.
interface bus;
  extern forkjoin task work();
  modport target (export work);
  modport initiator (import task work());
endinterface

module worker #(parameter int D = 1) (bus.target p);
  task p.work();
    #D $display("worker %0d finished at %0d", D, $time);
  endtask
endmodule

module cpu (bus.initiator p);
  initial begin
    #1 p.work();
    $display("call returned at %0d", $time);
  end
endmodule

module top;
  bus b();
  worker #(5) w5(.p(b));
  worker #(3) w3(.p(b));
  cpu c(.p(b));
endmodule
