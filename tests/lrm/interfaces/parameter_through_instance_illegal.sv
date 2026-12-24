// 6.20.2: a parameter reached through an instance name is hierarchical, unlike one through a port.
interface bus #(parameter int W = 8);
  logic [W-1:0] d;
endinterface

module top;
  bus #(16) i();
  localparam int N = i.W;
endmodule
