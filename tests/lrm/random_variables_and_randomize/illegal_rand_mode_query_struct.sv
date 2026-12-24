typedef struct { rand bit [3:0] a; } us_t;

class C;
  rand us_t s;
endclass

module top;
  C p = new;

  initial begin
    $display("%0d", p.s.rand_mode());
  end
endmodule
