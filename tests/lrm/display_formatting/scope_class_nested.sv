// In a method of a nested class %m names both classes.
module top;
  class Outer;
    class Inner;
      function void who();
        $display("%m");
      endfunction
    endclass
  endclass
  initial begin
    Outer::Inner i;
    i = new;
    i.who();
  end
endmodule
