// 6.5: a variable cannot have both a continuous and a procedural assignment, also
// when two modules make them through an output of a modport. The design is one
// line, because the LRM does not say which assignment is reported.
interface bus; logic [7:0] q; modport mp (output q); endinterface  module cont (bus.mp p); assign p.q = 8'h11; endmodule  module proc (bus.mp p); initial #1 p.q = 8'h22; endmodule  module top; bus b(); cont u1(.p(b)); proc u2(.p(b)); endmodule // illegal
