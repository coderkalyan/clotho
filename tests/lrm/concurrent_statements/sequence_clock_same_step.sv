// 16.5.2, example C2: an assertion clocked by a sequence is evaluated in the step of its match.
module top;
  bit clk, a;

  sequence seq1;
    @(posedge clk) 1;
  endsequence

  task tick(bit va);
    a = va;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  cover property (@seq1 a) $display("%0d covered", $time);

  initial begin
    tick(1);
    tick(0);
    tick(1);
  end
endmodule
