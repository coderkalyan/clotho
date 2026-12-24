// 6.5: one instance assigns an interface variable continuously, another procedurally.
interface bus;
  logic v;
endinterface

module driver #(parameter bit C = 0)(bus p);
  if (C) assign p.v = 1'b1; else initial p.v = 1'b0;
endmodule

module top;
  bus i();
  driver #(1) a(.p(i));
  driver #(0) b(.p(i));
endmodule
