// 25.3 (Syntax 25-1): an interface may contain a final procedure.
interface meter;
  int n = 0;
  final $display("final n=%0d", n);
endinterface

module top;
  meter i();
  initial #1 i.n = 4;
endmodule
