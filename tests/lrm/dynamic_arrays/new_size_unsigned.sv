// 7.5.1: the size operand is a longint: an unsigned 4-bit 9 is 9, not -7, and a 4-bit sum
// keeps its carry. That the operand is evaluated in the context of a longint is ruling D5.
module test;
  int d[];
  logic [3:0] n;
  logic [3:0] a;
  logic [3:0] b;
  initial begin
    n = 4'd9;
    d = new[n];
    $display("unsigned %0d", d.size());
    a = 4'd15;
    b = 4'd2;
    d = new[a + b];
    $display("carry %0d", d.size());
  end
endmodule
