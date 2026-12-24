// 25.7: a module can define a subroutine under the name of its interface port
// only if the modport exports it or the interface declares it extern. Importing
// it is not enough.
interface bus;
  modport mp (import ping);
  task ping();
    $display("ping");
  endtask
endinterface

module user (bus.mp p);
  task p.ping(); endtask // illegal
endmodule

module top;
  bus b();
  user u(.p(b));
endmodule
