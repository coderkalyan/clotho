// 8.25.1: outside the class, an explicit specialization or a typedef of one gives
// access to its value, type and local parameters.
class C #(int p = 1, type T = int);
  parameter int q = p + 4;
endclass

module t;
  int y = C#()::p;
  typedef C D;
  typedef C#(6) S;
  D obj = new;
  C#(3, byte)::T b;
  initial begin
    $display("C#()::p %0d", y);
    $display("typedef of C %0d", D::p);
    $display("typedef of C#(6) %0d", S::p);
    $display("C#(3)::p %0d", C#(3)::p);
    $display("C#()::q %0d", C#()::q);
    $display("C#(3)::q %0d", C#(3)::q);
    $display("handle %0d", obj.q);
    $display("type %0d", $bits(b));
  end
endmodule
