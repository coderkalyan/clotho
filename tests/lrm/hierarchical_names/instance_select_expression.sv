// 23.6: an instance select is any constant expression, a loop index included.
module leaf(input logic [3:0] id);
endmodule

module top;
  parameter int P = 1;
  wire [15:0] ids = 16'h0123;

  leaf u[0:3](ids);

  for (genvar i = 0; i < 2; i++) begin : g
    wire [3:0] id = u[i + 2].id;
  end

  initial begin
    #1;
    $display("parameter %h", u[P + 1].id);
    $display("loop index 0 %h", g[0].id);
    $display("loop index 1 %h", g[1].id);
  end
endmodule
