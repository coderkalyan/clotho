// 25.7: the argument names of a prototype, when given, are those of the
// declaration. The design is one line, because the LRM does not say whether the
// prototype or the declaration is reported.
interface bus; modport mp (import function void put(int w)); function void put(int v); $display("%0d", v); endfunction endinterface  module user (bus.mp p); endmodule  module top; bus i(); user u(.p(i)); endmodule // illegal
