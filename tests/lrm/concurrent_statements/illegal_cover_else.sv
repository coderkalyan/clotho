// 16.14.3: a cover statement has a pass statement only, no else clause.
module top;
  bit clk, a, b;
  int q;

  always @(posedge clk) q <= q + 1;

  task tick(bit va, bit vb);
    a = va; b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  cover property (@(posedge clk) a |-> b) $display("%0d covered q=%0d", $time, q); else $display("fail");

  initial begin
    tick(0, 0);
    tick(1, 0);
    tick(1, 1);
  end
endmodule
