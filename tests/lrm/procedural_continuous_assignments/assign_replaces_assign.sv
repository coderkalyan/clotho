// 10.6.1: a new assign to the same variable ends the previous one, so one deassign
// frees the variable.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] b = 4'd8;
  logic [3:0] q;

  initial begin
    assign q = a;
    #1 assign q = b;
    #1 $display("second assign: %0d", q);
    a = 4'd6;
    #1 $display("a changed: %0d", q);
    b = 4'd9;
    #1 $display("b changed: %0d", q);
    deassign q;
    q = 4'd3;
    #1 $display("deassigned and written: %0d", q);
    a = 4'd7;
    #1 $display("a changed again: %0d", q);
  end
endmodule
