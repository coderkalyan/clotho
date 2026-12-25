// 20.6.1 c, 6.22.1 c: each anonymous struct has a generated name of its own,
// shared by the variables of one declaration.
module top;
  struct {int a;} x, y;
  struct {int a;} z;
  initial begin
    $display("same declaration %b", $typename(x) == $typename(y));
    $display("other declaration %b", $typename(x) == $typename(z));
  end
endmodule
