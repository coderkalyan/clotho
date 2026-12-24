// 25.3 (Syntax 25-1): a defparam is a module item, not an interface item.
interface sub #(parameter int W = 8);
  logic [W-1:0] d;
endinterface

interface bus;
  sub s();
  defparam s.W = 4;
endinterface

module top;
  bus i();
endmodule
