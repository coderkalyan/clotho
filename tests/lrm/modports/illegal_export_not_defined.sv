// 25.7: a module connected to a modport that exports a subroutine has to define
// it. The design is one line, because the LRM does not say whether the export,
// the module or the connection is reported.
interface bus; modport mp (export task ping()); endinterface  module server (bus.mp p); initial #1 $display("no ping"); endmodule  module top; bus b(); server s(.p(b)); endmodule // illegal
