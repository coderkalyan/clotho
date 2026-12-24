// 25.3: a module cannot be declared in an interface.
interface bus;
  logic v;
  module leaf; endmodule
endinterface

module top;
  bus i();
endmodule
