// 10.6.1: an active assign overrides a blocking write. After deassign the variable
// keeps its value until it is assigned again.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] q = 4'd1;

  initial begin
    assign q = a;
    #1 q = 4'd9;
    $display("written while assigned: %0d", q);
    #1 deassign q;
    #1 $display("deassigned: %0d", q);
    a = 4'd7;
    #1 $display("a changed: %0d", q);
    q = 4'd3;
    #1 $display("written: %0d", q);
  end
endmodule
