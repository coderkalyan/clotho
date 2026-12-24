// 20.11, 16.3, 16.14.1: FailOff also stops the default fail action, $error, of immediate and
// concurrent assertions.
module top;
  bit clk, v;

  a1: assert property (@(posedge clk) v);

  initial begin
    $assertfailoff;
    a2: assert (v);
    #5 clk = 1;
    #5 $display("done");
  end
endmodule
