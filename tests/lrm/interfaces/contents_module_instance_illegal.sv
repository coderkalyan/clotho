// 25.3: a module cannot be instantiated in an interface.
module leaf;
endmodule

interface bus;
  logic v;
  leaf u();
endinterface

module top;
  bus i();
endmodule
