// The wrapper of 10.11: implicit nets of the aliases connect the pins of a
// library cell through .*
module lib1_dff(Reset, Clk, Data, Q, Q_Bar);
  input Reset, Clk, Data;
  output Q, Q_Bar;
  logic state;
  assign Q = state;
  assign Q_Bar = ~state;
  always @(posedge Clk or posedge Reset)
    if (Reset) state <= 1'b0;
    else state <= Data;
endmodule

module my_dff(rst, clk, d, q, q_bar);
  input rst, clk, d;
  output q, q_bar;
  alias rst = Reset = reset = RST;
  alias clk = Clk = clock = CLK;
  alias d = Data = data = D;
  alias q = Q;
  alias Q_ = q_bar = Q_Bar = qbar;
  lib1_dff my_dff (.*);
endmodule

module top;
  logic rst, clk, d;
  wire q, q_bar;
  my_dff dut(rst, clk, d, q, q_bar);

  initial begin
    rst = 1'b0; clk = 1'b0; d = 1'b1;
    #1 rst = 1'b1;
    #1 $display("reset: q=%b q_bar=%b", q, q_bar);
    rst = 1'b0;
    #1 clk = 1'b1;
    #1 $display("clocked: q=%b q_bar=%b", q, q_bar);
    $finish;
  end
endmodule
