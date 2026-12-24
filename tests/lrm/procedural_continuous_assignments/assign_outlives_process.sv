// 10.6: the assign stays in effect after the procedure that executed it ends, and
// another procedure can end it.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] q;

  initial assign q = a;

  initial begin
    #1 a = 4'd6;
    #1 $display("still assigned: %0d", q);
    deassign q;
    a = 4'd7;
    #1 $display("deassigned: %0d", q);
  end
endmodule
