// 18.3: excluding all named constants of an enum leaves no solution, also for an
// array element and a variable of a contained object.
typedef enum bit [2:0] {A = 3'd1, B = 3'd4} ab_e;

class Child;
  rand ab_e e;
endclass

class C;
  rand ab_e a [2];
  rand Child c = new;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize() with { a[1] != A; a[1] != B; };
    $display("element: neither ok=%0d", ok);
    ok = p.randomize() with { c.e != A; c.e != B; };
    $display("object: neither ok=%0d", ok);
  end
endmodule
