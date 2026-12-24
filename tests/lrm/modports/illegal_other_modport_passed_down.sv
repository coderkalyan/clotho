// 25.5: a port that has a modport cannot be passed to a module whose header names
// another one. The headers and the connection share a line, because the LRM does
// not say which is reported.
interface bus;
  logic [7:0] v = 8'h11;
  modport one (input v);
  modport two (input v);
endinterface

module leaf (bus.two q); initial #1 $display("%h", q.v); endmodule  module mid (bus.one p); leaf l(.q(p)); endmodule  module top; bus b(); mid m(.p(b)); endmodule // illegal
