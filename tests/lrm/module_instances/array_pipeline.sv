// 28.3.6: overlapping concatenations chain the instances of an array, p[4] to p[1]. Each of
// them holds an array sized by its parameter.
module flop(output logic q, input logic d, input logic clk);
  always @(posedge clk) q <= d;
endmodule

module row #(parameter int BITS = 1)
  (output wire [BITS-1:0] q, input wire [BITS-1:0] d, input wire clk);
  flop f[BITS-1:0](q, d, clk);
endmodule

module top;
  localparam int M = 3, N = 4;
  logic clk = 1'b0;
  logic [M-1:0] in;
  wire [M-1:0] out;
  wire [M*(N-1):1] t;
  row #(M) p[1:N]({out, t}, {t, in}, clk);
  initial begin
    for (int edge_no = 1; edge_no <= 6; edge_no++) begin
      case (edge_no)
        1: in = 3'd6;
        2: in = 3'd3;
        3: in = 3'd5;
        default: in = 3'd0;
      endcase
      #1 clk = 1'b1;
      #1 if (edge_no >= 4) $display("after edge %0d: %b", edge_no, out);
      clk = 1'b0;
      #1;
    end
  end
endmodule
