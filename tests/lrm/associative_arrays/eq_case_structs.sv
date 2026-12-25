// 11.4.5: === and !== on arrays of structs include the x and z bits of the members, and
// always give a known value.
module top;
  typedef struct {
    logic [3:0] f;
  } s_t;
  s_t a[int], b[int];
  initial begin
    a[1].f = 4'd5;
    b[1].f = 4'd5;
    $display("same === %b !== %b", a === b, a !== b);
    b[1].f = 4'd6;
    $display("known === %b !== %b", a === b, a !== b);
    a[1].f = 4'b0000;
    b[1].f = 4'bxxxx;
    $display("0 and x === %b !== %b", a === b, a !== b);
    a[1].f = 4'bxxxx;
    $display("x and x === %b !== %b", a === b, a !== b);
    b[1].f = 4'bzzzz;
    $display("x and z === %b !== %b", a === b, a !== b);
  end
endmodule
