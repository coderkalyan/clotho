// 11.4.1, 11.4.2, 7.2.1: a packed structure is one vector, and each member is its own target.
module top;
  typedef struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } pair_t;
  pair_t p;
  initial begin
    p = 8'h1f;
    p++;
    $display("%h", p);
    p.lo--;
    $display("%h", p);
    p += 8'h11;
    $display("%h", p);
  end
endmodule
