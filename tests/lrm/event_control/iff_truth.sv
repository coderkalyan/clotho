// 9.4.2.3 with 12.4: the iff expression is true as an if condition is. x and z
// are not true; a value with a 1 in any bit is not zero, so it is true.
module top;
  logic a = 0;
  logic [3:0] en = 4'b0000;
  int n;

  always @(a iff en) n++;

  task check(input logic [3:0] value);
    #1 en = value;
    #1 n = 0;
    #1 a = !a;
    #1 $display("%b: %0d", value, n);
  endtask

  initial begin
    check(4'b0000);
    check(4'bxxxx);
    check(4'bzzzz);
    check(4'b0001);
    check(4'b0100);
    check(4'b1x00);
  end
endmodule
