// 25.7, 25.7.3: importing a subroutine that another module defines needs the full
// prototype. The import and the call share a line, because the LRM does not say
// which of the two is reported.
interface bus; modport target (export ping); modport initiator (import ping); endinterface  module server (bus.target p); task p.ping(); $display("ping"); endtask endmodule  module user (bus.initiator p); initial #1 p.ping(); endmodule  module top; bus b(); server s(.p(b)); user u(.p(b)); endmodule // illegal
