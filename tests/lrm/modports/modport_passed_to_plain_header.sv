// 25.5, 23.3.3.4: a port that has a modport can be passed to a module whose header
// names none, which can use the listed items.
interface bus;
  logic [7:0] listed = 8'h11, hidden = 8'h22;
  modport mp (input listed);
endinterface

module leaf (bus q);
  initial #1 $display("%h", q.listed);
endmodule

module mid (bus.mp p);
  leaf l(.q(p));
endmodule

module top;
  bus b();
  mid m(.p(b));
endmodule
