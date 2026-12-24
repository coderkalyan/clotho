// An indexed operand is watched through both the index and the element it selects.
module top;
  logic [3:0] mem [4];
  logic [1:0] i;
  logic [3:0] y;
  assign y = mem[i];
  initial begin
    mem[1] = 4; mem[2] = 9; i = 1;
    #1 $display("start     y=%0d", y);
    mem[1] = 6;
    #1 $display("mem[1]=6  y=%0d", y);
    mem[2] = 8;
    #1 $display("mem[2]=8  y=%0d", y);
    i = 2;
    #1 $display("i=2       y=%0d", y);
    mem[2] = 3;
    #1 $display("mem[2]=3  y=%0d", y);
  end
endmodule
