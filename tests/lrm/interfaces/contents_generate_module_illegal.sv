// 27.3 (footnote 35): a generate block in an interface cannot instantiate a module either.
module leaf;
endmodule

interface bus;
  logic v;
  if (1) begin : g
    leaf u();
  end
endinterface

module top;
  bus i();
endmodule
