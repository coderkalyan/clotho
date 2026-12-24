// 23.3.2.2, 23.3.3: an output left unconnected is still a variable or net of the
// module, with its own drivers and readers.
module child(input clk, output logic [7:0] v = 8'h00, output wire [7:0] n);
  always @(posedge clk) v <= v + 8'h01;
  assign n = 8'h5a;
  wire [7:0] inverted = ~n;
endmodule

module top;
  logic clk = 1'b0;
  child c(.clk(clk), .v(), .n());

  initial begin
    repeat (3) begin
      #1 clk = 1'b1;
      #1 clk = 1'b0;
    end
    #1 $display("variable %h", c.v);
    $display("net %h", c.inverted);
  end
endmodule
