// 27.3 footnote 35: a generate block in an interface cannot hold a gate, which only a module can.
interface bus;
  wire y;
  if (1) begin : g buf b(y, 1'b1); end
endinterface

module top;
  bus i();
endmodule
