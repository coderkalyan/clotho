// 23.6: one path through a loop generate block, an instance array and a named block.
module leaf #(parameter int G = 0) (input logic [3:0] id);
  initial begin : blk
    int v;
    #1 v = G * 10 + id;
  end
endmodule

module top;
  wire [11:0] ids = 12'h123;

  for (genvar i = 0; i < 2; i++) begin : g
    leaf #(i) u[1:3](ids);
  end

  initial begin
    #2;
    $display("g[1].u[2] %0d", top.g[1].u[2].blk.v);
    $display("g[0].u[3] %0d", top.g[0].u[3].blk.v);
  end
endmodule
