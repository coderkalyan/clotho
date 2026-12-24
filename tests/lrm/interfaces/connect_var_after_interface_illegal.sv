// 23.2.2.3: after an interface port the direction defaults to inout, which cannot be var.
interface bus;
  logic v;
endinterface

module m(bus a, var logic b); endmodule module top; wire w; bus i(); m u(.a(i), .b(w)); endmodule
