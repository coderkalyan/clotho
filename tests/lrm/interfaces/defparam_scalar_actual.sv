// 25.3, 23.10.1: with a single interface as actual, a defparam may reach outside.
interface bus;
  logic v;
endinterface

module target #(parameter int W = 8);
  initial $display("W=%0d", W);
endmodule

module setter(bus p);
  defparam top.t.W = 4;
endmodule

module top;
  bus i();
  target t();
  setter s(.p(i));
endmodule
