// p and q refer to one object, so p.a[i] and q.a[i] are the same variable. Their
// sum is 2 only if the element is 1.
module top;
  class Inner;
    rand bit [1:0] a[2];
  endclass

  class Outer;
    rand Inner p, q;
    constraint c { foreach (p.a[i]) p.a[i] + q.a[i] == 2; }
    function new();
      p = new;
      q = p;
    endfunction
  endclass

  Outer o;
  int fails, wrong;

  initial begin
    o = new;
    repeat (50) begin
      if (o.randomize() != 1) fails++;
      foreach (o.p.a[i]) if (o.p.a[i] != 1) wrong++;
    end
    $display("fails=%0d wrong=%0d", fails, wrong);
  end
endmodule
