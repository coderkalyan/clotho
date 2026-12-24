// 25.3: the actual of an interface port shall not resolve through a generate block.
interface bus;
  logic [7:0] v;
endinterface

module m(bus p);
endmodule

module top;
  if (1) begin : g
    bus i();
  end
  m u(.p(g.i));
endmodule
