// 25.7.4: two modules cannot export the same function to an interface instance.
// The design is one line, because the LRM does not say whether an export, a
// definition or a connection is reported.
interface bus; modport mp (export function int scale(int x)); endinterface  module server (bus.mp p); function int p.scale(int x); return x * 3; endfunction endmodule  module top; bus b(); server s1(.p(b)); server s2(.p(b)); endmodule // illegal
