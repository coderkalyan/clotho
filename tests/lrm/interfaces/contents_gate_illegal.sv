// 25.3 (Syntax 25-1): a gate instance is a module item, not an interface item.
interface bus;
  logic v;
  wire w;
  buf g(w, v);
endinterface

module top;
  bus i();
endmodule
