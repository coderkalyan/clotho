// 27.6: zeros are added until no explicit name conflicts, including names declared later.
module top;
  if (1) begin
    initial begin : p
      $display("%m");
    end
  end
  int genblk1;
  int genblk01;
endmodule
