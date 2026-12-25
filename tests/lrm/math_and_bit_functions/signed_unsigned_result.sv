// 11.7, 20.5: $signed and $unsigned change only the signedness of the value,
// which then decides extension and comparison.
module top;
  int i;
  logic [3:0] u;
  logic signed [3:0] n;
  logic [7:0] a, b, c, none;
  logic signed [7:0] s;
  initial begin
    i = -4;
    u = 4'b1100;
    n = 4'b1100;
    none = 8'h00;
    a = $unsigned(i);
    b = $unsigned(n);
    s = $signed(u);
    c = none + $signed(u);
    $display("unsigned 32-bit %h", a);
    $display("unsigned zero-extends %h", b);
    $display("signed sign-extends %0d", s);
    $display("signed in unsigned sum %h", c);
    $display("signed below zero %b", $signed(u) < 0);
    $display("unsigned above zero %b", $unsigned(n) > 0);
  end
endmodule
