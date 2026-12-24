// 23.9: a name is declared once in a generate block, instantiated or not.
module top;
  if (0) begin : g
    int x;
    int x;
  end

  initial begin
    #1;
    $display("done");
  end
endmodule
