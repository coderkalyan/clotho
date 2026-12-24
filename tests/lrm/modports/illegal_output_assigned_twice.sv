// 6.5: a variable has one continuous assignment at most, also when two module
// instances assign it through an output of a modport. The design is one line,
// because the LRM does not say whether the assignment or an instance is reported.
interface bus; logic [7:0] q; modport mp (output q); endinterface  module drive (bus.mp p); assign p.q = 8'h11; endmodule  module top; bus b(); drive u1(.p(b)); drive u2(.p(b)); endmodule // illegal
