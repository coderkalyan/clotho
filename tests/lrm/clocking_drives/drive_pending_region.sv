// 14.16, 4.4.2.7, 4.4.2.8: a drive that has waited for its time also updates the
// signal in the Re-NBA region. All three mature at 15. The program looks in the
// Reactive region of that time step, and again after its Re-Inactive region.
module t;
  bit clk, a, b, c;
  clocking cb @(posedge clk);
    output a, b;
    output #10 c;
  endclocking
  initial repeat (4) #5 clk = !clk;
  initial begin
    @(cb);
    cb.b <= ##1 1;
    cb.c <= 1;
    #2 cb.a <= 1;
  end
  program p;
    initial begin
      #15 $display("Reactive: between events %b, cycle delay %b, skew %b", a, b, c);
      #0 $display("after #0: between events %b, cycle delay %b, skew %b", a, b, c);
      #1 $display("after #1: between events %b, cycle delay %b, skew %b", a, b, c);
    end
  endprogram
endmodule
