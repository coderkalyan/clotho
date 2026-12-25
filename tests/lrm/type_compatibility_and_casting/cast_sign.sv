// A sign cast keeps the self-determined width of its operand and changes only the signedness.
module top;
  logic [3:0] a = 9;
  logic [3:0] b = 4;
  logic signed [7:0] s = -3;
  logic [7:0] u = 200;
  int r;
  initial begin
    r = signed'(4'b1100);
    $display("literal %0d", r);
    r = signed'(u);
    $display("signed %0d", r);
    r = unsigned'(s);
    $display("unsigned %0d", r);
    r = signed'(a + b);
    $display("sum %0d", r);
  end
endmodule
