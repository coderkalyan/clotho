// 7.5.1, 8.7: a property initializer with new[] reads its source when each object is
// constructed; a method writes the elements by the plain name of the property.
module test;
  int seed[];
  class bag;
    int a[] = new[4](seed);
    function void set_last(int n);
      a[3] = n;
    endfunction
  endclass
  bag x;
  bag y;
  initial begin
    seed = new[2];
    seed[0] = 5;
    seed[1] = 6;
    x = new;
    seed = new[3];
    seed[0] = 7;
    seed[1] = 8;
    seed[2] = 9;
    y = new;
    $display("x %0d: %0d %0d %0d %0d", x.a.size(), x.a[0], x.a[1], x.a[2], x.a[3]);
    $display("y %0d: %0d %0d %0d %0d", y.a.size(), y.a[0], y.a[1], y.a[2], y.a[3]);
    x.set_last(2);
    $display("method %0d %0d", x.a[3], y.a[3]);
  end
endmodule
