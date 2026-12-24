// 25.7: a subroutine defined for an export has to match the exported prototype
// exactly, its return type included. The design is one line, because the LRM
// does not say whether the export, the definition or the connection is reported.
interface bus; modport mp (export function int scale(int x)); endinterface  module server (bus.mp p); function byte p.scale(int x); return 8'd3; endfunction endmodule  module top; bus b(); server s(.p(b)); endmodule // illegal
