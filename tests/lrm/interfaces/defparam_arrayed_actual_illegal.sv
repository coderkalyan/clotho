// 25.3: with an arrayed interface as actual, a defparam may not reach outside.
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
  bus arr[2]();
  target t();
  setter s(.p(arr[0]));
endmodule
