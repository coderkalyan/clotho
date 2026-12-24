// 25.7.4, A.1.6: only a task can be declared extern forkjoin, not a function.
interface bus;
  extern forkjoin task ping();
  extern forkjoin function void pong(); // illegal
  modport mp (export ping);
endinterface

module server (bus.mp p);
  task p.ping();
    $display("ping");
  endtask
endmodule

module top;
  bus b();
  server s(.p(b));
  initial #1 b.ping();
endmodule
