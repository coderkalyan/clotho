// 27.6: a construct that creates no instance takes a number; both branches of an if share one.
module top;
  if (0) begin
    initial $display("not selected");
  end
  for (genvar i = 0; i < 0; i++) begin
    initial $display("no iteration");
  end
  if (0) begin
    initial $display("not selected");
  end
  else begin
    initial begin : p
      $display("%m");
    end
  end
endmodule
