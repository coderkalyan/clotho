// 24.3, 23.2.2.1, 24.3.1: a program process waits on an input port declared in
// the program's body, and resumes in the Reactive region at each edge.
module top;
  logic clk = 0;
  int q = 0;
  p u(clk);
  always @(posedge clk) q <= q + 1;
  initial begin
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
  end
endmodule

program p(pclk);
  input pclk;
  initial
    repeat (2) begin
      @(posedge pclk);
      $display("edge at %0d q=%0d", $time, top.q);
    end
endprogram
