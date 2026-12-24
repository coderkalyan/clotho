// 23.6: a path can be waited on in an event expression, and an event triggered by it.
module source;
  logic clk = 0;
  event done, go;

  initial begin
    #1 clk = 1;
    #1 -> done;
  end

  initial begin
    @go;
    $display("go at %0d", $time);
  end
endmodule

module top;
  source u();

  initial begin
    @(posedge u.clk);
    $display("clk at %0d", $time);
    @u.done;
    $display("done at %0d", $time);
    -> u.go;
  end
endmodule
