// expression2 gates the explicit clocking event of the call. The gated ticks of c have
// v = 1, 2, 4, so v was 2 two of them back.
module top;
  bit clk, c, en;
  int v;

  cover property (@(posedge clk) $past(v, 2, en, @(posedge c)) == 2)
    $display("holds");

  task tick_c(input int value, input bit enable);
    v = value;
    en = enable;
    #5 c = 1;
    #5 c = 0;
  endtask

  initial begin
    tick_c(1, 1);
    tick_c(2, 1);
    tick_c(3, 0);
    tick_c(4, 1);
    #5 clk = 1;
    #5;
  end
endmodule
