// 20.6.1 a: a typedef that only renames a type is resolved.
module top;
  typedef bit node;
  typedef node node_again;
  typedef bit [1:5] bsix;
  node        a;
  node_again  b;
  node [2:0]  c;
  bsix [1:10] d;
  initial begin
    $display("once: %s", $typename(a));
    $display("twice: %s", $typename(b));
    $display("vector: %s", $typename(c));
    $display("staged vector: %s", $typename(d));
  end
endmodule
