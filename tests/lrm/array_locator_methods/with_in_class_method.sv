// In a method the with expression sees properties, arguments and methods as usual (7.12).
class Filter;
  int q[$];
  int limit;

  function bit even(int v);
    return v % 2 == 0;
  endfunction

  function int count(int extra);
    return q.find(x) with (x > limit + extra && even(x)).size();
  endfunction
endclass

module top;
  Filter f;
  initial begin
    f = new;
    f.q = '{4, 7, 8, 10};
    f.limit = 3;
    $display("count %0d", f.count(2));
  end
endmodule
