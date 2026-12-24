// 25.7: a call that binds arguments by name needs an import with a full
// prototype. The import and the call share a line, because the LRM does not say
// which of the two is reported.
interface bus; modport mp (import sub); function int sub(int a, int b); return a - b; endfunction endinterface  module user (bus.mp p); initial #1 $display("%0d", p.sub(.b(3), .a(10))); endmodule  module top; bus i(); user u(.p(i)); endmodule // illegal
