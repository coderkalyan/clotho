// 25.7.4: two modules cannot export the same task to an interface instance unless
// the interface declares it extern forkjoin. The design is one line, because the
// LRM does not say whether an export, a definition or a connection is reported.
interface bus; modport mp (export task ping()); endinterface  module server (bus.mp p); task p.ping(); $display("ping"); endtask endmodule  module top; bus b(); server s1(.p(b)); server s2(.p(b)); endmodule // illegal
