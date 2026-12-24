// 24.3, 24.3.1: a program process waiting on its own input port resumes in the
// Reactive region at each edge. The other ports changed in an earlier slot.
module top;
  logic clk = 0;
  logic [16:1] addr = 0;
  logic [7:0] d = 0;
  wire [7:0] data;
  int q = 0;
  assign data = d;
  test t(clk, addr, data);
  always @(posedge clk) q <= q + 1;
  initial begin
    #4 addr = 300;
    d = 44;
    #1 clk = 1;
    #5 clk = 0;
    #4 addr = 301;
    d = 45;
    #1 clk = 1;
  end
endmodule

program test(input clk, input [16:1] addr, inout [7:0] data);
  initial
    repeat (2) begin
      @(posedge clk);
      $display("addr=%0d data=%0d q=%0d", addr, data, top.q);
    end
endprogram
