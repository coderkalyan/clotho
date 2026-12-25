// 20.6.1 b, e, h: the base type of an enum is printed unless it is plain int,
// and the values have its width and sign.
module top;
  typedef enum bit [1:0] {R, G} two_t;
  typedef enum int {X, Y} plain_t;
  two_t   a;
  plain_t b;
  initial begin
    $display("bit [1:0]: %s", $typename(a));
    $display("int: %s", $typename(b));
  end
endmodule
