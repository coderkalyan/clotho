// 18.3: the limit to named constants holds for every active random variable of
// enum type, also for an array element and a variable of a contained object.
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
  int ok, out_a, out_c;

  initial begin
    repeat (40) begin
      ok += p.randomize();
      if (p.a[1] != A && p.a[1] != B) out_a++;
      if (p.c.e != A && p.c.e != B) out_c++;
    end
    $display("ok=%0d", ok);
    $display("element: outside=%0d", out_a);
    $display("object: outside=%0d", out_c);
  end
endmodule
