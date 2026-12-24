// 9.2.2.2: only the special forms claim the variables they assign. Plain always
// and initial procedures may assign the same variable.
module top;
  logic a = 0, b = 0;
  int y;

  always @(a) y = 1;
  always @(b) y = 2;

  initial begin
    #1 y = 5;
    #1 $display("initial: y=%0d", y);
    a = 1;
    #1 $display("first always: y=%0d", y);
    b = 1;
    #1 $display("second always: y=%0d", y);
  end
endmodule
