// 18.4: an enum member of a rand packed structure or packed untagged union is
// not limited to the named constants.
typedef enum bit [1:0] {A = 2'b00, B = 2'b11} ab_e;
typedef struct packed { ab_e v; } s_t;
typedef union packed { ab_e v; } u_t;

class C;
  rand s_t s;
  rand u_t u;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize() with { s == 2'b01; };
    $display("struct: ok=%0d s=%b", ok, p.s);
    ok = p.randomize() with { u == 2'b10; };
    $display("union: ok=%0d u=%b", ok, p.u);
  end
endmodule
