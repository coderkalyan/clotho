// 20.11, 16.5: attempts start in the Observed region, so Off or Kill in the Active region of a tick
// prevents the attempt of that tick.
module top;
  bit clk, use_off, use_kill, ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;

  always @(posedge clk) begin
    if (use_off) $assertoff;
    if (use_kill) $assertkill;
  end

  task tick(string what);
    ran = 0;
    #5 clk = 1;
    #5 clk = 0;
    $display("%s: ran %0d", what, ran);
  endtask

  initial begin
    use_off = 1;
    tick("Off");
    use_off = 0;
    $asserton;
    use_kill = 1;
    tick("Kill");
  end
endmodule
