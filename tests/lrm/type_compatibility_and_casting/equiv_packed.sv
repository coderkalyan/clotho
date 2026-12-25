// Packed types of the same size, state and sign are equivalent, so each can be passed by reference.
// One 4-state member makes a whole packed struct 4-state.
module top;
  typedef struct packed signed {bit [3:0] a, b;} pair_t;
  typedef struct packed {bit [3:0] a; logic [3:0] b;} mixed_t;
  pair_t p;
  bit signed [0:7] r;
  mixed_t m;
  logic [0:0] one;
  function automatic void set_byte(ref byte x);
    x = 8'sh5A;
  endfunction
  function automatic void set_logic(ref logic [7:0] x);
    x = 8'b1010_x01z;
  endfunction
  function automatic void set_scalar(ref logic x);
    x = 1'b1;
  endfunction
  initial begin
    set_byte(p);
    $display("struct %h %h", p.a, p.b);
    set_byte(r);
    $display("range %h", r);
    set_logic(m);
    $display("mixed %b %b", m.a, m.b);
    set_scalar(one);
    $display("scalar %b", one);
  end
endmodule
