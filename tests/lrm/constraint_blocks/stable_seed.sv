// Two objects of a class with the same seed get the same sequence of solutions (18.14,
// 18.15).
module t;
  class C;
    rand bit [7:0] a, b;
    constraint c { a < b; }
  endclass

  C p, q;
  bit same;

  initial begin
    p = new;
    q = new;
    p.srandom(1234);
    q.srandom(1234);
    same = 1;
    repeat (20) begin
      if (p.randomize() != 1 || q.randomize() != 1) same = 0;
      if (p.a != q.a || p.b != q.b) same = 0;
    end
    $display("same sequence: %0d", same);
  end
endmodule
