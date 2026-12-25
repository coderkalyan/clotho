// 9.4.2, 7.2.1: an edge on a member of a packed structure is detected on that
// member, not on the least significant bit of the structure.
module t;
  struct packed {
    logic clk;
    logic d;
  } p;
  int n;

  always @(posedge p.clk) n = n + 1;

  initial begin
    p = 2'b00;
    #1 p.d = 1'b1;
    #1 $display("%0d", n);
    p.clk = 1'b1;
    #1 $display("%0d", n);
  end
endmodule
