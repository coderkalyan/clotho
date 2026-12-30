// rand_mode(0) also applies to an array without elements: its size is state, so
// the array stays empty and n has to be 0.
module top;
  class C;
    rand bit [7:0] a[];
    rand bit [3:0] n;
    constraint c { a.size() == n; }
  endclass

  C c;
  int fails, filled, nonzero;

  initial begin
    c = new;
    c.a.rand_mode(0);
    repeat (50) begin
      if (c.randomize() != 1) fails++;
      if (c.a.size() != 0) filled++;
      if (c.n != 0) nonzero++;
    end
    $display("fails=%0d filled=%0d nonzero=%0d", fails, filled, nonzero);
  end
endmodule
