// A random condition is no guard: an x in a weight is an error in each call, and not only where the
// condition is true (18.5.3, 18.3, 18.5.12).
module t;
  class C;
    rand bit g, x;
    logic [3:0] w = 4'bxxxx;
    constraint c { if (g) x dist {0 := w, 1 := 1}; }
  endclass

  C c;
  int successes;

  initial begin
    c = new;
    repeat (50) if (c.randomize() == 1) successes++;
    $display("successes: %0d", successes);
  end
endmodule
