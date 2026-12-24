// 25.7: a call that uses a default argument value needs an import with a full
// prototype. The import and the call share a line, because the LRM does not say
// which of the two is reported.
interface bus; modport mp (import pick); function int pick(int x = 1); return x; endfunction endinterface  module user (bus.mp p); initial #1 $display("%0d", p.pick()); endmodule  module top; bus b(); user u(.p(b)); endmodule // illegal
