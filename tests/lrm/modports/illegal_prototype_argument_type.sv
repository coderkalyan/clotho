// 25.7, 6.22.1: the argument types of a prototype have to match those of the
// declaration. Vectors with different bounds are equivalent but do not match.
// The design is one line, because the LRM does not say whether the prototype or
// the declaration is reported.
interface bus; modport mp (import function void put(logic [0:7] v)); function void put(logic [7:0] v); $display("%h", v); endfunction endinterface  module user (bus.mp p); endmodule  module top; bus i(); user u(.p(i)); endmodule // illegal
