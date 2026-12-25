// 25.7: a prototype specifies the return type, so it is that of the declaration.
// The design is one line, because the LRM does not say whether the prototype or
// the declaration is reported.
interface bus; modport mp (import function bit same(int a)); function int same(int a); return a; endfunction endinterface  module user (bus.mp p); endmodule  module top; bus i(); user u(.p(i)); endmodule // illegal
