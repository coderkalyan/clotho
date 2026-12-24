// 25.5: "interface.modport_name" accepts only an interface that has the given
// modport. The header and the connection share a line, because the LRM does not
// say which of the two is reported.
interface bus;
  logic [7:0] v = 8'h11;
  modport other (input v);
endinterface

module show (interface.mp p); endmodule  module top; bus b(); show u(.p(b)); endmodule // illegal
