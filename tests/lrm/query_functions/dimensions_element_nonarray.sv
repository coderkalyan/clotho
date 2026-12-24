// 20.7: only an integer type with a predefined width counts as a packed array.
// Other elements add no dimension, though a packed struct or a string alone has
// one.
module top;
  typedef struct packed {logic [3:0] a, b;} pair_t;
  typedef enum logic [3:0] {A, B} code_t;
  pair_t s[4];
  code_t e[4];
  string t[4];
  initial begin
    $display("packed struct %0d", $dimensions(s));
    $display("enum %0d", $dimensions(e));
    $display("string %0d", $dimensions(t));
  end
endmodule
