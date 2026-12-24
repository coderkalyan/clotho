// 16.14.1: a null fail statement means no action; the default $error is only for an omitted else.
module top;
  bit clk, a;

  assert property (@(posedge clk) a) else ;

  initial begin
    #5 clk = 1;
    #5 $display("done");
  end
endmodule
