// 8.23: a nested class has no implicit access to non-static outer properties.
class Outer;
  int prop = 1;
  class Inner;
    function int peek();
      return prop;
    endfunction
  endclass
endclass

module t;
  Outer::Inner i = new;
  initial $display("%0d", i.peek());
endmodule
