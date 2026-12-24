// 8.27: a forward declaration can stand for a class with a parameter port list.
typedef class C;

module t;
  C #(1, real) v2;
  C #(.p(3), .T(byte)) v3;
  C v4;
  initial begin
    v2 = new;
    v3 = new;
    v4 = new;
    v2.x = 1.5;
    $display("by order %0d %0.1f", v2.p, v2.x);
    $display("by name %0d %0d", v3.p, $bits(v3.x));
    $display("default %0d %0d", v4.p, $bits(v4.x));
  end
endmodule

class C #(parameter p = 2, type T = int);
  T x;
endclass
