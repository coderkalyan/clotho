// 4.6: two updates of one variable are two events, so 1 -> 0 -> 1 has a posedge
// although the variable ends as it began.
module top;
  logic a = 1'b1;
  int posedges = 0;

  always @(posedge a) posedges = posedges + 1;

  initial begin
    #1;
    a <= 1'b0;
    a <= 1'b1;
    #1 $display("a=%b posedges=%0d", a, posedges);
  end
endmodule
