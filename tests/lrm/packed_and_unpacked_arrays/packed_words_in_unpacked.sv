module top;
  bit [3:0][7:0] joe [1:10];
  initial begin
    joe[8] = 32'h000000FF;
    joe[9] = joe[8] + 1;
    $display("%h", joe[9]);
    joe[6] = 32'hAABBCCDD;
    joe[7] = 32'h11223344;
    joe[7][3:2] = joe[6][1:0];
    $display("%h %h", joe[7], joe[6]);
  end
endmodule
