// The clock inferred from a procedure includes the iff condition.
module top;
  bit clk, en;
  int v;

  always @(posedge clk iff en)
    $display("v=%0d past=%0d", v, $past(v));

  task tick(input int value, input bit enable);
    v = value;
    en = enable;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    tick(1, 1);
    tick(2, 0);
    tick(3, 1);
  end
endmodule
