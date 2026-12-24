// 25.7: a prototype specifies the directions of the arguments, so they are those
// of the declaration. The design is one line, because the LRM does not say
// whether the prototype or the declaration is reported.
interface bus; modport mp (import task get(input int v)); task get(output int v); v = 42; endtask endinterface  module user (bus.mp p); endmodule  module top; bus i(); user u(.p(i)); endmodule // illegal
