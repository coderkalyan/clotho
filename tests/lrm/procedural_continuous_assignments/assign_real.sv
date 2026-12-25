// 10.6.1, 10.6.2, 6.4: a real variable is singular, so it can be the target of assign
// and of force.
module top;
  real r = 1.5;
  real q;

  initial begin
    assign q = r * 2.0;
    #1 $display("start: %.2f", q);
    r = 2.25;
    #1 $display("r changed: %.2f", q);
    q = 0.0;
    #1 $display("written while assigned: %.2f", q);
    force q = 7.25;
    #1 $display("forced: %.2f", q);
    q = 9.0;
    #1 $display("written while forced: %.2f", q);
    release q;
    #1 $display("released: %.2f", q);
    deassign q;
    q = 1.25;
    #1 $display("deassigned and written: %.2f", q);
  end
endmodule
