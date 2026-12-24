// 16.17, 14.10, 4.5: the action of an expect runs in the Reactive region. A module process then
// continues in the Active region, a program process stays in the Reactive region.
program p;
  initial begin
    repeat (2) @(posedge top.clk);
    expect (@(posedge top.clk) 1'b1) top.r <= 1;
    // still in the Reactive region, so before the Re-NBA update
    $display("program, after an action: r=%0d", top.r);
  end
endprogram

module top;
  bit clk, acted, q, r;

  p u();

  assert property (@(posedge clk) 1'b1) acted = 1;

  initial begin
    expect (@(posedge clk) 1'b1);
    // the Active region comes before the Reactive region of this pass
    $display("module, no action: acted=%0d", acted);
    expect (@(posedge clk) 1'b1) q <= 1;
    // the Active region comes again only after the Re-NBA update
    $display("module, after an action: q=%0d", q);
  end

  initial
    repeat (3) begin
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
