// 25.7: a task prototype specifies a task, so it cannot import a function, not
// even a void one. The design is one line, because the LRM does not say whether
// the prototype or the declaration is reported.
interface bus; modport mp (import task put(int v)); function void put(int v); $display("%0d", v); endfunction endinterface  module user (bus.mp p); endmodule  module top; bus i(); user u(.p(i)); endmodule // illegal
