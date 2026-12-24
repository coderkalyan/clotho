// Every operand is watched, including the branch the condition does not select.
module top;
  logic s;
  logic [3:0] a, b, y;
  assign y = s ? a : b;
  initial begin
    s = 1; a = 1; b = 2;
    #1 $display("start  y=%0d", y);
    b = 3;
    #1 $display("b=3    y=%0d", y);
    s = 0;
    #1 $display("s=0    y=%0d", y);
    a = 7;
    #1 $display("a=7    y=%0d", y);
    b = 5;
    #1 $display("b=5    y=%0d", y);
    s = 1;
    #1 $display("s=1    y=%0d", y);
  end
endmodule
