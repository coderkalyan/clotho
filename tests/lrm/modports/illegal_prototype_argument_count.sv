// 25.7: a prototype has as many arguments as the declaration. The design is one
// line, because the LRM does not say whether the prototype or the declaration is
// reported.
interface bus; modport mp (import function void put(int a)); function void put(int a, int b); $display("%0d %0d", a, b); endfunction endinterface  module user (bus.mp p); endmodule  module top; bus i(); user u(.p(i)); endmodule // illegal
