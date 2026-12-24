// 24.3.1, 24.4: at every edge a program waits for, it runs after all design
// events of the slot, including those that follow a clock driven by an NBA.
// The design's own assignments and resolved nets stay in the active region set.
module top;
  bit clk, clk2;
  int q1 = 0, q2 = 0;
  wire n1, n2;
  p u();
  assign n1 = q2[0];
  assign n2 = n1;
  assign n2 = 1'bz;
  initial begin
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
  end
  always @(posedge clk) begin
    clk2 <= 1;
    q1 <= q1 + 1;
  end
  always @(negedge clk) clk2 <= 0;
  always @(posedge clk2) q2 <= q2 + 1;
  always @(n2) if ($time > 0) $display("design n2=%b", n2);
endmodule

program p;
  initial
    repeat (2) begin
      @(posedge top.clk);
      $display("program q1=%0d q2=%0d", top.q1, top.q2);
    end
endprogram
