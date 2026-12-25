// 9.4.2, Table 9-2, 10.4.2: a nonblocking update to or from x and z is an edge or a
// change by the same table as any other write.
module top;
  logic clk, s;

  always @(posedge clk) $display("posedge at %0d", $time);
  always @(negedge clk) $display("negedge at %0d", $time);
  always @(s) $display("change at %0d", $time);

  initial begin
    #1 clk <= 1'b0;  // from x
    #1 clk <= 1'bx;
    #1 clk <= 1'b1;
    #1 clk <= 1'bz;
    #1 clk <= 1'bx;  // no edge
    #1 s <= 1'bz;    // from x
    #1 s <= 1'bx;
  end
endmodule
