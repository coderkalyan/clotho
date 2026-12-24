// 25.10, 25.5.2: a modport named only in the port connection restricts access
// too. The access and the connection that forbids it share a line, because
// the LRM does not say which of the two is reported.
interface bus;
  logic [7:0] listed = 8'h11, hidden = 8'h22;
  modport mp (input listed);
endinterface

module show (bus p); initial #1 $display("%h", p.hidden); endmodule  module top; bus b(); show u(.p(b.mp)); endmodule // illegal
