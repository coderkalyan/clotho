// 27.6: the explicit name of another generate block also conflicts, so a zero is added.
module top;
  if (1) begin : genblk2
  end
  if (1) begin
    initial begin : p
      $display("%m");
    end
  end
endmodule
