// 7.5.1: a dynamic array property is sized by its declaration for each object, and is a
// target of new[] inside and outside the class.
module test;
  class bag;
    int v[] = new[2];
    function void grow();
      v = new[v.size() + 1](v);
    endfunction
  endclass
  bag a;
  bag b;
  initial begin
    a = new;
    b = new;
    a.v[0] = 5;
    a.grow();
    $display("%0d %0d", a.v.size(), b.v.size());
    $display("%0d %0d", a.v[0], b.v[0]);
    b.v = new[6];
    $display("%0d %0d", a.v.size(), b.v.size());
  end
endmodule
