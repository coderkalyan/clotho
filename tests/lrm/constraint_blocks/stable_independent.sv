// The solutions of an object do not depend on random numbers drawn by the thread or by
// other objects between its calls (18.14.3).
module t;
  class C;
    rand bit [7:0] a, b;
    constraint c { a < b; }
  endclass

  C p, q, other;
  bit [15:0] values[20];
  int unsigned drawn;
  bit same;

  initial begin
    p = new;
    q = new;
    other = new;
    p.srandom(1234);
    q.srandom(1234);
    same = 1;
    foreach (values[i]) begin
      if (p.randomize() != 1) same = 0;
      values[i] = {p.a, p.b};
    end
    foreach (values[i]) begin
      drawn = $urandom;
      if (other.randomize() != 1 || q.randomize() != 1) same = 0;
      if ({q.a, q.b} != values[i]) same = 0;
    end
    $display("same sequence: %0d", same);
  end
endmodule
