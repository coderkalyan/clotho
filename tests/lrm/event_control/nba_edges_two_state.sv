// 9.4.2, Table 9-2, 10.4.2: nonblocking updates of a 2-state variable are detected as
// edges in both directions.
module top;
  bit clk;
  int rises, falls;

  always @(posedge clk) rises++;
  always @(negedge clk) falls++;

  initial begin
    repeat (3) begin
      #1 clk <= 1;
      #1 clk <= 0;
    end
    #1 $display("posedge %0d, negedge %0d", rises, falls);
  end
endmodule
