// 23.3.3: each connection of an instance is an assignment of its own, so one net
// or variable may be on an output and an input of the same instance, through a
// register or through combinational logic.
module increment(input clk, input [7:0] i, output logic [7:0] o = 8'h00);
  always @(posedge clk) o <= i + 8'h01;
endmodule

module adder(input [7:0] a, b, c, output [7:0] t, s);
  assign t = a + 8'h01;
  assign s = a + b + c;
endmodule

module top;
  logic clk = 1'b0;
  wire [7:0] n;
  logic [7:0] v;
  increment on_net(clk, n, n);
  increment on_variable(clk, v, v);

  logic [7:0] x = 8'h10;
  wire [7:0] t, s;
  adder loop(x, x, t, t, s);

  initial begin
    repeat (3) begin
      #1 clk = 1'b1;
      #1 clk = 1'b0;
    end
    #1 $display("register on a net %h", n);
    $display("register on a variable %h", v);
    $display("combinational, x=10: %h", s);
    x = 8'hff;
    #1 $display("combinational, x=ff: %h", s);
  end
endmodule
