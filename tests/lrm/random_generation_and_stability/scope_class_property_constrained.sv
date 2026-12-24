// 18.12, 18.12.1: the constraints of the class do not apply to
// std::randomize(x) with, called in a method on a property. They do apply to
// the class method randomize(x) with, called without std::.
module top;
  class C;
    rand int x;
    constraint below_ten { x < 10; }

    function void run();
      int ok;
      ok = std::randomize(x) with { x == 500; };
      $display("with std::: ok=%0d x=%0d", ok, x);
      ok = randomize(x) with { x == 600; };
      $display("without std::: ok=%0d x=%0d", ok, x);
    endfunction
  endclass

  C o;

  initial begin
    o = new;
    o.run();
  end
endmodule
