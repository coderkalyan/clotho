// 25.5, 25.10: a port that has a modport keeps its restriction when it is passed
// to a module whose header names none. The access and the connections share a
// line, because the LRM does not say which is reported.
interface bus;
  logic [7:0] listed = 8'h11, hidden = 8'h22;
  modport mp (input listed);
endinterface

module leaf (bus q); initial #1 $display("%h", q.hidden); endmodule  module mid (bus.mp p); leaf l(.q(p)); endmodule  module top; bus b(); mid m(.p(b)); endmodule // illegal
