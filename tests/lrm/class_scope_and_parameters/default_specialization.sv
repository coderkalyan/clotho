// 8.25: C, C#(), a typedef of C and C#(1) are all the default specialization, one type.
class C #(int p = 1);
  int v;
endclass
typedef C T;

module t;
  C a;
  C#() b;
  T c;
  C#(1) d;
  initial begin
    a = new;
    a.v = 9;
    b = a;
    c = b;
    d = c;
    a = d;
    $display("%0d %0d %0d", d.v, d.p, d == a);
  end
endmodule
