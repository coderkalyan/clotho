// The operand of a cast to a type is evaluated as if assigned to that type, or to the base type of
// an enum: a carry is kept, and an unsized literal fills the whole width.
module top;
  typedef logic [39:0] vector_t;
  typedef enum logic [39:0] {W0} wide_t;
  typedef enum bit [2:0] {N0} narrow_t;
  logic [7:0] a = 200;
  logic [7:0] b = 100;
  bit [1:0] x = 3;
  initial begin
    $display("sum %0d", int'(a + b));
    $display("vector x %h", vector_t'('hx));
    $display("enum sum %0d", narrow_t'(x + 2'd1));
    $display("enum ones %0d", narrow_t'('1));
    $display("enum x %h", wide_t'('hx));
    $display("enum z %h", wide_t'('hz3));
  end
endmodule
